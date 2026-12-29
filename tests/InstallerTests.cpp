// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_test_macros.hpp>
#include "installer/GitHubUpdater.h"
#include "installer/InstallEngine.h"
#include "installer/InstallerTypes.h"
#include "installer/Manifest.h"
#include "installer/PayloadArchive.h"
#include "installer/WindowsIntegration.h"

#include <cstring>
#include <map>
#include <vector>

using namespace musika::installer;

namespace
{
struct TempDirFixture
{
    juce::File dir;

    TempDirFixture()
    {
        dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("MusikaInstallerTests-" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()));
        dir.createDirectory();
    }

    ~TempDirFixture()
    {
        dir.deleteRecursively();
    }
};

void writeLE16(std::vector<std::uint8_t>& buf, std::size_t off, std::uint16_t v)
{
    buf[off]     = static_cast<std::uint8_t>(v & 0xFFu);
    buf[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
}

void writeLE32(std::vector<std::uint8_t>& buf, std::size_t off, std::uint32_t v)
{
    buf[off]     = static_cast<std::uint8_t>(v & 0xFFu);
    buf[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    buf[off + 2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    buf[off + 3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
}

// Builds a minimal valid synthetic PE64 stub (no signature initially).
std::vector<std::uint8_t> makeSyntheticPE64Stub()
{
    constexpr std::size_t kPeOffset = 0x80;
    constexpr std::size_t kOptSize = 240; // standard PE32+ optional header with 16 data directories
    std::vector<std::uint8_t> stub(kPeOffset + 24 + kOptSize + 64, 0);

    // DOS header
    stub[0] = 'M';
    stub[1] = 'Z';
    writeLE32(stub, 0x3C, static_cast<std::uint32_t>(kPeOffset));

    // PE signature
    stub[kPeOffset]     = 'P';
    stub[kPeOffset + 1] = 'E';

    // COFF header SizeOfOptionalHeader
    writeLE16(stub, kPeOffset + 20, static_cast<std::uint16_t>(kOptSize));

    // OptionalHeader PE32+ magic & NumberOfRvaAndSizes
    const std::size_t optOff = kPeOffset + 24;
    writeLE16(stub, optOff, 0x020Bu);
    writeLE32(stub, optOff + 108, 16u);
    return stub;
}

// Appends synthetic Authenticode WIN_CERTIFICATE table and updates DataDirectory[4].
void appendSyntheticAuthenticodeCert(const juce::File& peFile, std::size_t zeroPadBytes = 0)
{
    juce::MemoryBlock bytes;
    REQUIRE(peFile.loadFileAsData(bytes));
    std::vector<std::uint8_t> data(static_cast<const std::uint8_t*>(bytes.getData()),
                                   static_cast<const std::uint8_t*>(bytes.getData()) + bytes.getSize());

    // Optional 0..7 zero padding bytes (matching signtool 8-byte alignment behavior)
    data.insert(data.end(), zeroPadBytes, 0u);

    const std::uint32_t certFileOffset = static_cast<std::uint32_t>(data.size());
    constexpr std::uint32_t kCertSize = 128;
    data.insert(data.end(), kCertSize, 0xABu);
    // Minimal WIN_CERTIFICATE header: dwLength, wRevision, wCertificateType
    writeLE32(data, certFileOffset, kCertSize);
    writeLE16(data, certFileOffset + 4, 0x0200u);
    writeLE16(data, certFileOffset + 6, 0x0002u);

    // Update PE32+ IMAGE_DIRECTORY_ENTRY_SECURITY (index 4 at optOff + 112 + 32)
    constexpr std::size_t kSecDirOff = 0x80 + 24 + 112 + 4 * 8;
    writeLE32(data, kSecDirOff, certFileOffset);
    writeLE32(data, kSecDirOff + 4, kCertSize);

    REQUIRE(peFile.replaceWithData(data.data(), data.size()));
}

juce::File createZipWithEntries(const juce::File& zipFile, const std::vector<std::pair<juce::String, juce::String>>& entries)
{
    juce::ZipFile::Builder builder;
    for (const auto& [name, content] : entries)
    {
        auto* utf8 = content.toRawUTF8();
        auto len = static_cast<std::size_t>(std::strlen(utf8));
        // Builder::addEntry takes ownership of the InputStream pointer and deletes it.
        builder.addEntry(new juce::MemoryInputStream(utf8, len, true), 5, name, juce::Time::getCurrentTime());
    }

    zipFile.deleteFile();
    juce::FileOutputStream out(zipFile);
    REQUIRE(out.openedOk());
    REQUIRE(builder.writeToStream(out, nullptr));
    out.flush();
    return zipFile;
}

class MockHttpClient final : public HttpClient
{
public:
    std::map<juce::String, HttpResponse> responses;
    std::map<juce::String, juce::MemoryBlock> downloads;

    HttpResponse getString(const juce::String& url, const juce::String&) override
    {
        auto it = responses.find(url);
        if (it != responses.end())
            return it->second;
        HttpResponse r;
        r.statusCode = 404;
        r.errorMessage = "Not mocked: " + url;
        return r;
    }

    Result downloadFile(const juce::String& url, const juce::File& destFile, const Callbacks&) override
    {
        auto it = downloads.find(url);
        if (it == downloads.end())
            return Result::fail("Download URL not mocked: " + url);
        destFile.getParentDirectory().createDirectory();
        if (!destFile.replaceWithData(it->second.getData(), it->second.getSize()))
            return Result::fail("Failed to write mock download.");
        return Result::success();
    }
};
} // namespace

// ── 1. SemVer ────────────────────────────────────────────────────────────────
TEST_CASE("SemVer parsing and comparison", "[installer]")
{
    const auto v090 = SemVer::parse("v0.9.0");
    REQUIRE(v090.major == 0);
    REQUIRE(v090.minor == 9);
    REQUIRE(v090.patch == 0);
    REQUIRE(v090.prerelease.isEmpty());
    REQUIRE(v090.toString() == "0.9.0");

    const auto v080 = SemVer::parse("0.8.0");
    const auto v090rc1 = SemVer::parse("0.9.0-rc.1");
    const auto v090rc2 = SemVer::parse("0.9.0-rc.2");
    const auto v090rc10 = SemVer::parse("0.9.0-rc.10");
    const auto v090alpha = SemVer::parse("v0.9.0-alpha.1+build.42");
    const auto v100 = SemVer::parse("1.0.0");

    REQUIRE(v080 < v090alpha);
    REQUIRE(v090alpha < v090rc1);
    REQUIRE(v090rc1 < v090rc2);
    REQUIRE(v090rc2 < v090rc10);
    REQUIRE(v090rc10 < v090);
    REQUIRE(v090 < v100);
    REQUIRE(v090 == SemVer::parse("0.9.0"));
    REQUIRE_FALSE(SemVer::parse("not-a-version").isValid());
}

// ── 2. PayloadArchive (unsigned + synthetic PE64 with trailing cert) ─────────
TEST_CASE("PayloadArchive round-trip on unsigned and PE64-signed fixtures", "[installer]")
{
    TempDirFixture tmp;

    const auto payloadZip = createZipWithEntries(tmp.dir.getChildFile("payload.zip"), {
        { "Musika.exe", "fake-musika-binary-v090" },
        { "Demos/Pixel Plains.musika", "fake-demo-project" }
    });
    const auto expectedSha = PayloadArchive::computeSha256Hex(payloadZip);
    REQUIRE(expectedSha.length() == 64);

    // Unsigned PE64 fixture
    {
        const auto exe = tmp.dir.getChildFile("UnsignedSetup.exe");
        const auto stub = makeSyntheticPE64Stub();
        REQUIRE(exe.replaceWithData(stub.data(), stub.size()));
        REQUIRE_FALSE(PayloadArchive::hasEmbeddedPayload(exe));

        const auto writeRes = PayloadArchive::writePayloadToFile(exe, payloadZip);
        REQUIRE(writeRes.ok);
        REQUIRE(PayloadArchive::hasEmbeddedPayload(exe));

        const auto footer = PayloadArchive::readFooter(exe);
        REQUIRE(footer.has_value());
        REQUIRE(footer->payloadOffset == stub.size());
        REQUIRE(footer->payloadSize == static_cast<std::uint64_t>(payloadZip.getSize()));
        REQUIRE(footer->sha256Hex().equalsIgnoreCase(expectedSha));

        const auto extracted = tmp.dir.getChildFile("out-unsigned.zip");
        REQUIRE(PayloadArchive::extractEmbeddedPayloadZip(exe, extracted).ok);
        REQUIRE(PayloadArchive::computeSha256Hex(extracted).equalsIgnoreCase(expectedSha));
    }

    // Signed PE64 fixture with trailing WIN_CERTIFICATE (exact offset)
    {
        const auto exe = tmp.dir.getChildFile("SignedSetup.exe");
        const auto stub = makeSyntheticPE64Stub();
        REQUIRE(exe.replaceWithData(stub.data(), stub.size()));
        REQUIRE(PayloadArchive::writePayloadToFile(exe, payloadZip).ok);
        const auto unsignedSize = static_cast<std::uint64_t>(exe.getSize());

        appendSyntheticAuthenticodeCert(exe, 0);
        REQUIRE(static_cast<std::uint64_t>(exe.getSize()) > unsignedSize);
        REQUIRE(PayloadArchive::findLogicalOverlayEnd(exe) == unsignedSize);
        REQUIRE(PayloadArchive::hasEmbeddedPayload(exe));

        const auto extracted = tmp.dir.getChildFile("out-signed.zip");
        REQUIRE(PayloadArchive::extractEmbeddedPayloadZip(exe, extracted).ok);
        REQUIRE(PayloadArchive::computeSha256Hex(extracted).equalsIgnoreCase(expectedSha));
    }

    // Signed PE64 fixture with 3 zero alignment padding bytes before WIN_CERTIFICATE
    {
        const auto exe = tmp.dir.getChildFile("SignedPaddedSetup.exe");
        const auto stub = makeSyntheticPE64Stub();
        REQUIRE(exe.replaceWithData(stub.data(), stub.size()));
        REQUIRE(PayloadArchive::writePayloadToFile(exe, payloadZip).ok);

        appendSyntheticAuthenticodeCert(exe, 3);
        REQUIRE(PayloadArchive::hasEmbeddedPayload(exe));

        const auto extracted = tmp.dir.getChildFile("out-signed-padded.zip");
        REQUIRE(PayloadArchive::extractEmbeddedPayloadZip(exe, extracted).ok);
        REQUIRE(PayloadArchive::computeSha256Hex(extracted).equalsIgnoreCase(expectedSha));
    }

    // Tampered payload fails SHA-256 verification
    {
        const auto exe = tmp.dir.getChildFile("TamperedSetup.exe");
        const auto stub = makeSyntheticPE64Stub();
        REQUIRE(exe.replaceWithData(stub.data(), stub.size()));
        REQUIRE(PayloadArchive::writePayloadToFile(exe, payloadZip).ok);

        juce::MemoryBlock data;
        REQUIRE(exe.loadFileAsData(data));
        static_cast<std::uint8_t*>(data.getData())[stub.size()] ^= 0xFFu;
        REQUIRE(exe.replaceWithData(data.getData(), data.getSize()));

        const auto extracted = tmp.dir.getChildFile("out-tampered.zip");
        const auto res = PayloadArchive::extractEmbeddedPayloadZip(exe, extracted);
        REQUIRE_FALSE(res.ok);
        REQUIRE_FALSE(extracted.existsAsFile());
    }
}

// ── 3. Zip-slip rejection ────────────────────────────────────────────────────
TEST_CASE("PayloadArchive rejects unsafe zip-slip archive paths", "[installer]")
{
    REQUIRE(PayloadArchive::isSafeRelativePath("Musika.exe"));
    REQUIRE(PayloadArchive::isSafeRelativePath("Demos/Pixel Plains.musika"));
    REQUIRE(PayloadArchive::isSafeRelativePath("Licenses/JUCE.txt"));

    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath(""));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("../evil.exe"));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("Demos/../../evil.exe"));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("Demos\\..\\evil.exe"));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("/etc/passwd"));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("\\Windows\\System32\\evil.dll"));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("C:\\evil.exe"));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("C:evil.exe"));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("Musika.exe:hiddenstream"));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("CON"));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("foo/NUL.txt"));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("trailingdot."));
    REQUIRE_FALSE(PayloadArchive::isSafeRelativePath("trailingspace "));

    TempDirFixture tmp;
    const auto badZip = createZipWithEntries(tmp.dir.getChildFile("evil.zip"), {
        { "Musika.exe", "ok" },
        { "../escape.exe", "evil" }
    });
    const auto dest = tmp.dir.getChildFile("extract");
    const auto res = PayloadArchive::extractZipEntriesSafe(badZip, dest);
    REQUIRE_FALSE(res.ok);
    REQUIRE_FALSE(tmp.dir.getChildFile("escape.exe").existsAsFile());
}

// ── 4. Manifest round-trip, SHA-256 & repair diffing ─────────────────────────
TEST_CASE("Manifest JSON round-trip and installation diffing", "[installer]")
{
    TempDirFixture tmp;
    const auto installDir = tmp.dir.getChildFile("install");
    const auto userDataDir = tmp.dir.getChildFile("userdata");
    installDir.createDirectory();
    userDataDir.createDirectory();

    const auto okFile = installDir.getChildFile("Musika.exe");
    const auto corruptFile = installDir.getChildFile("vcruntime140.dll");
    const auto outdatedFile = installDir.getChildFile("NOTICE.md");
    const auto obsoleteFile = installDir.getChildFile("Uninstall.exe");
    const auto userProject = userDataDir.getChildFile("MySong.musika");

    okFile.replaceWithText("good-binary", false, false, "\n");
    corruptFile.replaceWithText("corrupted-bytes", false, false, "\n");
    outdatedFile.replaceWithText("old-notice", false, false, "\n");
    obsoleteFile.replaceWithText("legacy-uninstaller", false, false, "\n");
    userProject.replaceWithText("my-precious-song", false, false, "\n");

    const auto goodSha = PayloadArchive::computeSha256Hex(okFile);
    const auto expectedDllSha = PayloadArchive::computeSha256Bytes("clean-dll", 9);
    const auto oldNoticeSha = PayloadArchive::computeSha256Hex(outdatedFile);
    const auto newNoticeSha = PayloadArchive::computeSha256Bytes("new-notice", 10);
    const auto missingDemoSha = PayloadArchive::computeSha256Bytes("demo", 4);

    Manifest target;
    target.version = "0.9.0";
    target.platform = "windows-x64";
    target.generatedUtc = "2026-12-29T00:00:00Z";
    target.files = {
        { "Musika.exe", "core", okFile.getSize(), goodSha },
        { "vcruntime140.dll", "core", 9, expectedDllSha },
        { "NOTICE.md", "core", 10, newNoticeSha },
        { "Demos/Voidquake.musika", "demos", 4, missingDemoSha }
    };

    const auto manifestPath = tmp.dir.getChildFile("manifest.json");
    REQUIRE(target.saveToFile(manifestPath).ok);
    const auto loaded = Manifest::loadFromFile(manifestPath);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->version == "0.9.0");
    REQUIRE(loaded->files.size() == 4);
    REQUIRE(loaded->totalSizeBytes("core") == okFile.getSize() + 19);
    REQUIRE(loaded->totalSizeBytes("demos") == 4);

    Manifest installed;
    installed.version = "0.8.0";
    installed.files = {
        { "Musika.exe", "core", okFile.getSize(), goodSha },
        { "NOTICE.md", "core", outdatedFile.getSize(), oldNoticeSha },
        { "Uninstall.exe", "core", obsoleteFile.getSize(), PayloadArchive::computeSha256Hex(obsoleteFile) },
        { "../userdata/MySong.musika", "core", 10, "0000" } // unsafe path must be ignored
    };

    const auto diffs = diffInstallation(installDir, *loaded, installed);
    auto findFinding = [&](const juce::String& path) -> std::optional<RepairFinding>
    {
        for (const auto& d : diffs)
            if (d.relativePath.equalsIgnoreCase(path))
                return d.finding;
        return std::nullopt;
    };

    REQUIRE(findFinding("Musika.exe") == RepairFinding::ok);
    REQUIRE(findFinding("vcruntime140.dll") == RepairFinding::corrupted);
    REQUIRE(findFinding("NOTICE.md") == RepairFinding::outdated);
    REQUIRE(findFinding("Demos/Voidquake.musika") == RepairFinding::missing);
    REQUIRE(findFinding("Uninstall.exe") == RepairFinding::obsolete);
    REQUIRE_FALSE(findFinding("../userdata/MySong.musika").has_value());
    REQUIRE(userProject.existsAsFile());
}

// ── 5. GitHubUpdater JSON, Markdown, SHA-256 & mock HttpClient ───────────────
TEST_CASE("GitHubUpdater parses releases, markdown cards, and HTTP errors", "[installer]")
{
    const juce::String sampleJson = R"json({
        "tag_name": "v0.9.0",
        "name": "Musika 0.9.0",
        "prerelease": false,
        "published_at": "2026-12-29T12:00:00Z",
        "html_url": "https://github.com/T03TU/Musika/releases/tag/v0.9.0",
        "body": "### Added\n- **OCTAFORM Synth:** New 8-operator FM engine with [presets](https://example.com).\n- **KINETIK Drums:** Sample-based drum machine.\n- **Studio Setup:** Native dark installer.\n- **Universal Looper:** Real-time looping.\n- **Extra item:** Should be capped at 4 cards.",
        "assets": [
            { "name": "Musika-0.9.0-Windows-x64-Setup.exe", "size": 25000000, "browser_download_url": "https://github.com/T03TU/Musika/releases/download/v0.9.0/Musika-0.9.0-Windows-x64-Setup.exe" },
            { "name": "Musika-0.9.0-Windows-x64-Setup.exe.sha256", "size": 100, "browser_download_url": "https://github.com/T03TU/Musika/releases/download/v0.9.0/Musika-0.9.0-Windows-x64-Setup.exe.sha256" },
            { "name": "Musika-0.9.0-Windows-x64-payload.zip", "size": 24000000, "browser_download_url": "https://github.com/T03TU/Musika/releases/download/v0.9.0/Musika-0.9.0-Windows-x64-payload.zip" },
            { "name": "Musika-0.9.0-Windows-x64-payload.zip.sha256", "size": 100, "browser_download_url": "https://github.com/T03TU/Musika/releases/download/v0.9.0/Musika-0.9.0-Windows-x64-payload.zip.sha256" },
            { "name": "Musika-0.9.0-Windows-x64-manifest.json", "size": 1200, "browser_download_url": "https://github.com/T03TU/Musika/releases/download/v0.9.0/Musika-0.9.0-Windows-x64-manifest.json" }
        ]
    })json";

    auto mock = std::make_shared<MockHttpClient>();
    const juce::String latestUrl = juce::String(kGitHubApiBase) + "/releases/latest";

    // Success case
    mock->responses[latestUrl] = { 200, sampleJson, {}, {} };
    GitHubUpdater updater(mock);
    const auto okFetch = updater.fetchLatestRelease();
    REQUIRE(okFetch.result.ok);
    REQUIRE(okFetch.release.has_value());
    REQUIRE(okFetch.release->version == SemVer::parse("0.9.0"));
    REQUIRE(okFetch.release->setupExeUrl.endsWith("-Setup.exe"));
    REQUIRE(okFetch.release->payloadZipUrl.endsWith("-payload.zip"));
    REQUIRE(okFetch.release->manifestUrl.endsWith("-manifest.json"));
    REQUIRE(okFetch.release->whatsNewCards.size() == 4);
    REQUIRE(okFetch.release->whatsNewCards[0].title == "OCTAFORM Synth");
    REQUIRE(okFetch.release->whatsNewCards[0].summary.contains("presets"));
    REQUIRE_FALSE(okFetch.release->whatsNewCards[0].summary.contains("https://"));

    // Rate limit (403)
    const auto futureEpoch = juce::String((juce::Time::getCurrentTime().toMilliseconds() / 1000) + 600);
    mock->responses[latestUrl] = { 403, "{}", futureEpoch, {} };
    const auto rlFetch = updater.fetchLatestRelease();
    REQUIRE_FALSE(rlFetch.result.ok);
    REQUIRE(rlFetch.rateLimited);
    REQUIRE(rlFetch.result.errorMessage.containsIgnoreCase("rate limit"));

    // 404 not found
    mock->responses[latestUrl] = { 404, "{}", {}, {} };
    const auto nfFetch = updater.fetchLatestRelease();
    REQUIRE_FALSE(nfFetch.result.ok);
    REQUIRE(nfFetch.notFound);

    // Offline (status 0)
    mock->responses[latestUrl] = { 0, {}, {}, "Network unreachable" };
    const auto offFetch = updater.fetchLatestRelease();
    REQUIRE_FALSE(offFetch.result.ok);
    REQUIRE(offFetch.offline);

    // SHA-256 file parsing & download verification
    const auto body = "hello-update";
    const auto bodySha = PayloadArchive::computeSha256Bytes(body, std::strlen(body));
    const auto parsedSha = GitHubUpdater::parseSha256File(
        bodySha + "  Musika-0.9.0-Windows-x64-payload.zip\n",
        "Musika-0.9.0-Windows-x64-payload.zip");
    REQUIRE(parsedSha == bodySha);

    // Mismatched filename must NOT fall back to an unrelated entry's hash.
    REQUIRE(GitHubUpdater::parseSha256File(
        bodySha + "  Musika-0.9.0-Windows-x64-Setup.exe\n",
        "Musika-0.9.0-Windows-x64-payload.zip").isEmpty());

    // Bare hash line (no filename) is still accepted.
    REQUIRE(GitHubUpdater::parseSha256File(bodySha + "\n", "Musika-0.9.0-Windows-x64-payload.zip") == bodySha);

    // Invalid release tags are rejected before hitting HTTP.
    REQUIRE_FALSE(updater.fetchReleaseByTag("../evil").result.ok);
    REQUIRE_FALSE(updater.fetchReleaseByTag("v0.9.0?foo=bar").result.ok);
    REQUIRE_FALSE(updater.fetchReleaseByTag("v0.9.0/extra").result.ok);
    REQUIRE_FALSE(updater.fetchReleaseByTag("v0.9.0#frag").result.ok);
    REQUIRE_FALSE(updater.fetchReleaseByTag("v0.9.0\\bad").result.ok);

    TempDirFixture tmp;
    const juce::String dlUrl = "https://example.invalid/payload.zip";
    mock->downloads[dlUrl] = juce::MemoryBlock(body, std::strlen(body));
    const auto dlDest = tmp.dir.getChildFile("dl.zip");
    REQUIRE(updater.downloadAndVerifyFile(dlUrl, dlDest, bodySha).ok);
    REQUIRE(dlDest.existsAsFile());

    const auto badDest = tmp.dir.getChildFile("bad.zip");
    REQUIRE_FALSE(updater.downloadAndVerifyFile(dlUrl, badDest, "deadbeef" + bodySha.substring(8)).ok);
    REQUIRE_FALSE(badDest.existsAsFile());
}

// ── 6. CLI flag parsing ──────────────────────────────────────────────────────
TEST_CASE("CliOptions parses studio setup and legacy flags", "[installer]")
{
    const auto opts = CliOptions::parseCommandLine(
        "--mode=repair --silent --no-launch --delete-self --install-dir=\"C:\\Program Files\\Musika Studio\" --user-data-dir=\"D:\\Audio\\Musika Data\" --target-dir=\"C:\\Musika\"");

    REQUIRE(opts.mode == SetupMode::repair);
    REQUIRE(opts.modeExplicit);
    REQUIRE(opts.silent);
    REQUIRE(opts.noLaunch);
    REQUIRE(opts.deleteSelf);
    REQUIRE(opts.installDir.getFullPathName().endsWith("Musika Studio"));
    REQUIRE(opts.userDataDir.getFullPathName().endsWith("Musika Data"));
    REQUIRE(opts.targetDir.getFullPathName().endsWith("Musika"));

    const auto legacy = CliOptions::parseCommandLine("/S --uninstall");
    REQUIRE(legacy.silent);
    REQUIRE(legacy.mode == SetupMode::uninstall);
    REQUIRE(legacy.modeExplicit);

    const auto roundTrip = CliOptions::parseCommandLine(opts.toCommandLineArgs());
    REQUIRE(roundTrip.mode == SetupMode::repair);
    REQUIRE(roundTrip.silent == opts.silent);
    REQUIRE(roundTrip.noLaunch == opts.noLaunch);
    REQUIRE(roundTrip.deleteSelf == opts.deleteSelf);
}

// ── 7. Uninstall keepUserData safety invariant ───────────────────────────────
TEST_CASE("Uninstall keepUserData strictly protects userDataDir", "[installer]")
{
    TempDirFixture tmp;
    const auto installDir = tmp.dir.getChildFile("Musika");
    const auto userDataDir = installDir.getChildFile("UserData"); // worst-case nested inside installDir!
    const auto siblingDir = tmp.dir.getChildFile("Musika2");

    installDir.createDirectory();
    userDataDir.createDirectory();
    siblingDir.createDirectory();

    const auto exe = installDir.getChildFile("Musika.exe");
    const auto project = userDataDir.getChildFile("Song.musika");
    const auto nestedProject = userDataDir.getChildFile("Projects").getChildFile("Track.musika");
    const auto siblingFile = siblingDir.getChildFile("KeepMe.txt");

    exe.replaceWithText("exe", false, false, "\n");
    project.replaceWithText("song", false, false, "\n");
    nestedProject.getParentDirectory().createDirectory();
    nestedProject.replaceWithText("track", false, false, "\n");
    siblingFile.replaceWithText("sibling", false, false, "\n");

    REQUIRE_FALSE(isPathWithinDirectory(siblingDir, installDir));
    REQUIRE(isPathWithinDirectory(nestedProject, userDataDir));
    REQUIRE(WindowsIntegration::isCloudSyncedPath(juce::File::createFileWithoutCheckingPath("C:\\Users\\Test\\OneDrive\\Musika")));
    REQUIRE(WindowsIntegration::isCloudSyncedPath(juce::File::createFileWithoutCheckingPath("C:\\Users\\Test\\OneDrive - Studio\\Musika")));
    REQUIRE_FALSE(WindowsIntegration::isCloudSyncedPath(juce::File::createFileWithoutCheckingPath("C:\\Users\\Test\\Documents\\Musika")));

    UninstallOptions opts;
    opts.installDir = installDir;
    opts.userDataDir = userDataDir;
    opts.keepUserData = true;
    opts.removeShortcuts = false;
    opts.removeFileAssociations = false;
    opts.removePreferences = false;

    const auto targets = InstallEngine::planUninstallTargets(opts);
    for (const auto& t : targets)
    {
        REQUIRE_FALSE(isPathWithinDirectory(t, userDataDir));
        REQUIRE_FALSE(t == siblingFile);
    }

    InstallEngine engine;
    const auto summary = engine.runUninstall(opts);
    REQUIRE(summary.result.ok);
    REQUIRE_FALSE(exe.existsAsFile());
    REQUIRE(project.existsAsFile());
    REQUIRE(nestedProject.existsAsFile());
    REQUIRE(siblingFile.existsAsFile());
}

// ── 8. Backup creation & atomic rollback on mid-install failure ──────────────
TEST_CASE("InstallEngine creates settings backup and rolls back on mid-install failure", "[installer]")
{
    TempDirFixture tmp;
    const auto userDataDir = tmp.dir.getChildFile("UserData");
    const auto installDir = tmp.dir.getChildFile("Install");
    const auto stagingDir = tmp.dir.getChildFile("Staging");
    installDir.createDirectory();
    stagingDir.createDirectory();

    // Backup creation creates timestamped directory under <userData>/Projects/Backup/
    InstallEngine engine;
    juce::File backupDir;
    REQUIRE(engine.createSettingsBackup(userDataDir, "0.8.0", backupDir).ok);
    REQUIRE(backupDir.isDirectory());
    REQUIRE(isPathWithinDirectory(backupDir, userDataDir.getChildFile("Projects").getChildFile("Backup")));
    REQUIRE(backupDir.getChildFile("backup-info.txt").existsAsFile());

    // Atomic file swap rollback on simulated mid-install failure
    installDir.getChildFile("a.bin").replaceWithText("original-a", false, false, "\n");
    installDir.getChildFile("b.bin").replaceWithText("original-b", false, false, "\n");
    stagingDir.getChildFile("a.bin").replaceWithText("new-a", false, false, "\n");
    stagingDir.getChildFile("b.bin").replaceWithText("new-b", false, false, "\n");

    const auto failRes = InstallEngine::applyAtomicFileSwap(
        stagingDir, installDir, { "a.bin", "b.bin" }, {}, /*failAfterCount*/ 1);
    REQUIRE_FALSE(failRes.ok);

    // Original files must be fully restored and zero temp/rollback files left behind.
    REQUIRE(installDir.getChildFile("a.bin").loadFileAsString().trim() == "original-a");
    REQUIRE(installDir.getChildFile("b.bin").loadFileAsString().trim() == "original-b");
    REQUIRE_FALSE(installDir.getChildFile("a.bin.musika-tmp").existsAsFile());
    REQUIRE_FALSE(installDir.getChildFile("a.bin.musika-rollback").existsAsFile());
    REQUIRE_FALSE(installDir.getChildFile("b.bin.musika-tmp").existsAsFile());
    REQUIRE_FALSE(installDir.getChildFile("b.bin.musika-rollback").existsAsFile());

    // Clean swap succeeds
    const auto okRes = InstallEngine::applyAtomicFileSwap(stagingDir, installDir, { "a.bin", "b.bin" });
    REQUIRE(okRes.ok);
    REQUIRE(installDir.getChildFile("a.bin").loadFileAsString().trim() == "new-a");
    REQUIRE(installDir.getChildFile("b.bin").loadFileAsString().trim() == "new-b");
}
