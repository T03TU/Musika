// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "PayloadArchive.h"
#include <algorithm>
#include <cstring>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <bcrypt.h>
#endif

namespace musika::installer
{

// ── InstallerTypes helpers (kept here so target source list stays minimal) ───

SemVer SemVer::parse(const juce::String& text)
{
    SemVer v;
    auto s = text.trim();
    if (s.startsWithIgnoreCase("v"))
        s = s.substring(1);

    // Strip build metadata (+...)
    const int plusPos = s.indexOfChar('+');
    if (plusPos >= 0)
        s = s.substring(0, plusPos);

    const int dashPos = s.indexOfChar('-');
    if (dashPos >= 0)
    {
        v.prerelease = s.substring(dashPos + 1).trim();
        s = s.substring(0, dashPos);
    }

    const auto parts = juce::StringArray::fromTokens(s, ".", "");
    if (parts.size() >= 1 && parts[0].containsOnly("0123456789") && parts[0].isNotEmpty())
        v.major = parts[0].getIntValue();
    else
        return {};

    if (parts.size() >= 2 && parts[1].containsOnly("0123456789") && parts[1].isNotEmpty())
        v.minor = parts[1].getIntValue();
    if (parts.size() >= 3 && parts[2].containsOnly("0123456789") && parts[2].isNotEmpty())
        v.patch = parts[2].getIntValue();

    return v;
}

juce::String SemVer::toString() const
{
    juce::String out;
    out << major << '.' << minor << '.' << patch;
    if (prerelease.isNotEmpty())
        out << '-' << prerelease;
    return out;
}

int SemVer::compare(const SemVer& a, const SemVer& b) noexcept
{
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;

    const bool aPre = a.prerelease.isNotEmpty();
    const bool bPre = b.prerelease.isNotEmpty();
    if (aPre == bPre)
    {
        if (!aPre)
            return 0;

        // Compare dot-separated prerelease identifiers per SemVer 2.0.0
        const auto aParts = juce::StringArray::fromTokens(a.prerelease, ".", "");
        const auto bParts = juce::StringArray::fromTokens(b.prerelease, ".", "");
        const int n = juce::jmin(aParts.size(), bParts.size());
        for (int i = 0; i < n; ++i)
        {
            const auto& ap = aParts[i];
            const auto& bp = bParts[i];
            if (ap == bp)
                continue;
            const bool aNum = ap.isNotEmpty() && ap.containsOnly("0123456789");
            const bool bNum = bp.isNotEmpty() && bp.containsOnly("0123456789");
            if (aNum && bNum)
            {
                const auto ai = ap.getLargeIntValue();
                const auto bi = bp.getLargeIntValue();
                if (ai != bi)
                    return ai < bi ? -1 : 1;
                continue;
            }
            if (aNum != bNum)
                return aNum ? -1 : 1;
            const int cmp = ap.compare(bp);
            if (cmp != 0)
                return cmp < 0 ? -1 : 1;
        }
        if (aParts.size() != bParts.size())
            return aParts.size() < bParts.size() ? -1 : 1;
        return 0;
    }

    // Prerelease is lower precedence than stable release.
    return aPre ? -1 : 1;
}

juce::String setupModeToString(SetupMode mode)
{
    switch (mode)
    {
        case SetupMode::hub:       return "hub";
        case SetupMode::install:   return "install";
        case SetupMode::update:    return "update";
        case SetupMode::repair:    return "repair";
        case SetupMode::uninstall: return "uninstall";
    }
    return "hub";
}

SetupMode parseSetupMode(const juce::String& text)
{
    const auto lower = text.trim().toLowerCase();
    if (lower == "install")   return SetupMode::install;
    if (lower == "update")    return SetupMode::update;
    if (lower == "repair")    return SetupMode::repair;
    if (lower == "uninstall") return SetupMode::uninstall;
    return SetupMode::hub;
}

namespace
{
juce::StringArray tokenizeCommandLine(const juce::String& commandLine)
{
    juce::StringArray tokens;
    const auto len = commandLine.length();
    int i = 0;

    while (i < len)
    {
        while (i < len && juce::CharacterFunctions::isWhitespace(commandLine[i]))
            ++i;
        if (i >= len)
            break;

        juce::String token;
        bool inQuotes = false;
        while (i < len)
        {
            const auto ch = commandLine[i];
            if (ch == '"')
            {
                inQuotes = !inQuotes;
                ++i;
                continue;
            }
            if (!inQuotes && juce::CharacterFunctions::isWhitespace(ch))
                break;
            token += ch;
            ++i;
        }
        if (token.isNotEmpty())
            tokens.add(token);
    }

    return tokens;
}

juce::File resolveCliPath(const juce::String& raw)
{
    auto clean = raw.unquoted().trim();
    if (clean.isEmpty())
        return {};
    return juce::File::isAbsolutePath(clean)
        ? juce::File(clean)
        : juce::File::getCurrentWorkingDirectory().getChildFile(clean);
}
} // namespace

CliOptions CliOptions::parseCommandLine(const juce::String& commandLine)
{
    CliOptions opts;
    const auto tokens = tokenizeCommandLine(commandLine);

    for (int i = 0; i < tokens.size(); ++i)
    {
        const auto& tok = tokens[i];
        if (tok.startsWithIgnoreCase("--mode="))
        {
            opts.mode = parseSetupMode(tok.substring(7));
            opts.modeExplicit = true;
        }
        else if (tok.equalsIgnoreCase("--mode") && i + 1 < tokens.size())
        {
            opts.mode = parseSetupMode(tokens[++i]);
            opts.modeExplicit = true;
        }
        else if (tok.equalsIgnoreCase("--silent") || tok.equalsIgnoreCase("/S"))
        {
            opts.silent = true;
        }
        else if (tok.equalsIgnoreCase("--uninstall"))
        {
            opts.mode = SetupMode::uninstall;
            opts.modeExplicit = true;
        }
        else if (tok.equalsIgnoreCase("--no-launch"))
        {
            opts.noLaunch = true;
        }
        else if (tok.equalsIgnoreCase("--delete-self"))
        {
            opts.deleteSelf = true;
        }
        else if (tok.startsWithIgnoreCase("--install-dir="))
        {
            opts.installDir = resolveCliPath(tok.substring(14));
        }
        else if (tok.equalsIgnoreCase("--install-dir") && i + 1 < tokens.size())
        {
            opts.installDir = resolveCliPath(tokens[++i]);
        }
        else if (tok.startsWithIgnoreCase("--user-data-dir="))
        {
            opts.userDataDir = resolveCliPath(tok.substring(16));
        }
        else if (tok.equalsIgnoreCase("--user-data-dir") && i + 1 < tokens.size())
        {
            opts.userDataDir = resolveCliPath(tokens[++i]);
        }
        else if (tok.startsWithIgnoreCase("--target-dir="))
        {
            opts.targetDir = resolveCliPath(tok.substring(13));
        }
        else if (tok.equalsIgnoreCase("--target-dir") && i + 1 < tokens.size())
        {
            opts.targetDir = resolveCliPath(tokens[++i]);
        }
    }

    return opts;
}

juce::String CliOptions::toCommandLineArgs() const
{
    juce::StringArray args;
    if (modeExplicit || mode != SetupMode::hub)
        args.add("--mode=" + setupModeToString(mode));
    if (silent)
        args.add("--silent");
    if (noLaunch)
        args.add("--no-launch");
    if (deleteSelf)
        args.add("--delete-self");
    if (installDir != juce::File())
        args.add("--install-dir=" + installDir.getFullPathName().quoted());
    if (userDataDir != juce::File())
        args.add("--user-data-dir=" + userDataDir.getFullPathName().quoted());
    if (targetDir != juce::File())
        args.add("--target-dir=" + targetDir.getFullPathName().quoted());
    return args.joinIntoString(" ");
}

std::vector<ComponentInfo> defaultComponents()
{
    return {
        {
            ComponentId::core,
            "Musika Core + Built-in Synths",
            "Main DAW executable, HEXION / OCTAFORM / KINETIK engines, maintenance tool, runtime libraries, and license files.",
            45LL * 1024 * 1024,
            true,
            true
        },
        {
            ComponentId::demos,
            "Demo Projects",
            "Midnight Ballroom, Pixel Plains, and Voidquake sample .musika projects.",
            1350000LL,
            false,
            true
        },
        {
            ComponentId::desktopShortcut,
            "Create Desktop Shortcut",
            "Place a quick-launch Musika icon on your Windows Desktop.",
            0,
            false,
            true
        },
        {
            ComponentId::fileAssoc,
            "Associate .musika Project Files",
            "Open .musika project files directly in Musika when double-clicked.",
            0,
            false,
            true
        }
    };
}

bool isPathWithinDirectory(const juce::File& candidate, const juce::File& directory)
{
    if (candidate == juce::File() || directory == juce::File())
        return false;

    auto candPath = candidate.getFullPathName().replaceCharacter('\\', '/');
    auto dirPath  = directory.getFullPathName().replaceCharacter('\\', '/');

    while (candPath.length() > 1 && candPath.endsWithChar('/'))
        candPath = candPath.dropLastCharacters(1);
    while (dirPath.length() > 1 && dirPath.endsWithChar('/'))
        dirPath = dirPath.dropLastCharacters(1);

    // Handle Windows drive roots like "C:" or "C:/"
    if (dirPath.length() == 2 && dirPath[1] == ':')
        dirPath += "/";

#if JUCE_WINDOWS
    const bool caseInsensitive = true;
#else
    const bool caseInsensitive = false;
#endif

    const auto cmpCand = caseInsensitive ? candPath.toLowerCase() : candPath;
    const auto cmpDir  = caseInsensitive ? dirPath.toLowerCase()  : dirPath;

    if (cmpCand == cmpDir)
        return true;

    const auto prefix = cmpDir.endsWithChar('/') ? cmpDir : (cmpDir + "/");
    return cmpCand.startsWith(prefix);
}

// ── PayloadFooter helpers ────────────────────────────────────────────────────

bool PayloadFooter::hasValidMagic() const noexcept
{
    return std::memcmp(magic, kPayloadMagic, sizeof(kPayloadMagic)) == 0
        && formatVersion == kPayloadFormatVersion;
}

juce::String PayloadFooter::sha256Hex() const
{
    return juce::String::toHexString(payloadSha256.data(), static_cast<int>(payloadSha256.size()), 0).toLowerCase();
}

// ── PayloadArchive implementation ────────────────────────────────────────────

namespace
{
std::uint16_t readLE16(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint16_t>(p[0] | (static_cast<std::uint16_t>(p[1]) << 8));
}

std::uint32_t readLE32(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint32_t>(p[0])
         | (static_cast<std::uint32_t>(p[1]) << 8)
         | (static_cast<std::uint32_t>(p[2]) << 16)
         | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint64_t readLE64(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint64_t>(readLE32(p))
         | (static_cast<std::uint64_t>(readLE32(p + 4)) << 32);
}

void writeLE32(std::uint8_t* p, std::uint32_t v) noexcept
{
    p[0] = static_cast<std::uint8_t>(v & 0xFFu);
    p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
}

void writeLE64(std::uint8_t* p, std::uint64_t v) noexcept
{
    writeLE32(p, static_cast<std::uint32_t>(v & 0xFFFFFFFFull));
    writeLE32(p + 4, static_cast<std::uint32_t>((v >> 32) & 0xFFFFFFFFull));
}

bool hexToBytes32(const juce::String& hex, std::array<std::uint8_t, 32>& out)
{
    const auto clean = hex.trim().toLowerCase();
    if (clean.length() != 64 || !clean.containsOnly("0123456789abcdef"))
        return false;
    for (std::size_t i = 0; i < 32; ++i)
        out[i] = static_cast<std::uint8_t>(clean.substring(static_cast<int>(i * 2), static_cast<int>(i * 2 + 2)).getHexValue32());
    return true;
}

bool isReservedWindowsName(const juce::String& segment)
{
    const int dot = segment.indexOfChar('.');
    const auto base = (dot >= 0 ? segment.substring(0, dot) : segment).toUpperCase();
    if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL")
        return true;
    if ((base.startsWith("COM") || base.startsWith("LPT")) && base.length() == 4)
    {
        const auto d = base[3];
        return d >= '1' && d <= '9';
    }
    return false;
}

std::optional<PayloadFooter> readFooterAt(juce::FileInputStream& stream, std::uint64_t endOffset)
{
    if (endOffset < kPayloadFooterSize)
        return std::nullopt;
    if (!stream.setPosition(static_cast<juce::int64>(endOffset - kPayloadFooterSize)))
        return std::nullopt;

    std::uint8_t buf[kPayloadFooterSize] {};
    if (stream.read(buf, static_cast<int>(kPayloadFooterSize)) != static_cast<int>(kPayloadFooterSize))
        return std::nullopt;

    PayloadFooter footer;
    std::memcpy(footer.magic, buf, 8);
    footer.payloadOffset = readLE64(buf + 8);
    footer.payloadSize   = readLE64(buf + 16);
    footer.formatVersion = readLE32(buf + 24);
    footer.flags         = readLE32(buf + 28);
    std::memcpy(footer.payloadSha256.data(), buf + 32, 32);

    if (!footer.hasValidMagic())
        return std::nullopt;
    if (footer.payloadSize == 0)
        return std::nullopt;
    if (footer.payloadOffset + footer.payloadSize > endOffset - kPayloadFooterSize)
        return std::nullopt;

    return footer;
}
} // namespace

namespace PayloadArchive
{

std::uint64_t findLogicalOverlayEnd(const juce::File& file)
{
    if (!file.existsAsFile())
        return 0;

    const auto fileSize = static_cast<std::uint64_t>(file.getSize());
    if (fileSize < 64)
        return fileSize;

    juce::FileInputStream stream(file);
    if (!stream.openedOk())
        return fileSize;

    std::uint8_t dosHeader[64] {};
    if (stream.read(dosHeader, 64) != 64)
        return fileSize;

    // Check MZ signature
    if (dosHeader[0] != 'M' || dosHeader[1] != 'Z')
        return fileSize;

    const std::uint64_t peOffset = readLE32(dosHeader + 0x3C);
    if (peOffset + 24 > fileSize)
        return fileSize;

    if (!stream.setPosition(static_cast<juce::int64>(peOffset)))
        return fileSize;

    std::uint8_t peHeader[24] {};
    if (stream.read(peHeader, 24) != 24)
        return fileSize;

    // Check PE\0\0 signature
    if (peHeader[0] != 'P' || peHeader[1] != 'E' || peHeader[2] != 0 || peHeader[3] != 0)
        return fileSize;

    const std::uint16_t sizeOfOpt = readLE16(peHeader + 20);
    if (sizeOfOpt < 2 || peOffset + 24 + sizeOfOpt > fileSize)
        return fileSize;

    std::uint8_t optBuf[240] {};
    const auto toRead = static_cast<int>(juce::jmin<std::size_t>(sizeof(optBuf), sizeOfOpt));
    if (stream.read(optBuf, toRead) != toRead)
        return fileSize;

    const std::uint16_t optMagic = readLE16(optBuf);
    std::size_t numRvaOffset = 0;
    std::size_t secDirOffset = 0;

    if (optMagic == 0x020B) // PE32+ (64-bit)
    {
        numRvaOffset = 108;
        secDirOffset = 112 + 4 * 8; // IMAGE_DIRECTORY_ENTRY_SECURITY == 4
    }
    else if (optMagic == 0x010B) // PE32 (32-bit)
    {
        numRvaOffset = 92;
        secDirOffset = 96 + 4 * 8;
    }
    else
    {
        return fileSize;
    }

    if (static_cast<std::size_t>(toRead) < secDirOffset + 8)
        return fileSize;

    const std::uint32_t numRvaAndSizes = readLE32(optBuf + numRvaOffset);
    if (numRvaAndSizes <= 4)
        return fileSize;

    // NOTE: IMAGE_DIRECTORY_ENTRY_SECURITY.VirtualAddress is a raw FILE OFFSET, not an RVA.
    const std::uint64_t certFileOffset = readLE32(optBuf + secDirOffset);
    const std::uint64_t certSize       = readLE32(optBuf + secDirOffset + 4);

    if (certFileOffset >= kPayloadFooterSize && certSize > 0 && certFileOffset + certSize <= fileSize)
        return certFileOffset;

    return fileSize;
}

std::optional<PayloadFooter> readFooter(const juce::File& file)
{
    if (!file.existsAsFile())
        return std::nullopt;

    const std::uint64_t overlayEnd = findLogicalOverlayEnd(file);
    if (overlayEnd < kPayloadFooterSize)
        return std::nullopt;

    juce::FileInputStream stream(file);
    if (!stream.openedOk())
        return std::nullopt;

    // Try directly at overlayEnd first.
    if (auto footer = readFooterAt(stream, overlayEnd))
        return footer;

    // Authenticode signing pads the file with 0..7 zero bytes to align WIN_CERTIFICATE on an 8-byte boundary.
    const std::uint64_t fileSize = static_cast<std::uint64_t>(file.getSize());
    if (overlayEnd < fileSize && overlayEnd >= kPayloadFooterSize + 1)
    {
        for (std::uint64_t pad = 1; pad <= 7 && overlayEnd - pad >= kPayloadFooterSize; ++pad)
        {
            if (!stream.setPosition(static_cast<juce::int64>(overlayEnd - pad)))
                break;
            std::uint8_t byte = 0xFF;
            if (stream.read(&byte, 1) != 1 || byte != 0)
                break;
            if (auto footer = readFooterAt(stream, overlayEnd - pad))
                return footer;
        }
    }

    return std::nullopt;
}

bool hasEmbeddedPayload(const juce::File& file)
{
    return readFooter(file).has_value();
}

Result extractEmbeddedPayloadZip(const juce::File& exeFile,
                                 const juce::File& outZip,
                                 const Callbacks& callbacks)
{
    const auto footerOpt = readFooter(exeFile);
    if (!footerOpt)
        return Result::fail("No valid embedded MSKPAYL1 payload footer found in " + exeFile.getFileName());

    const auto& footer = *footerOpt;
    juce::FileInputStream in(exeFile);
    if (!in.openedOk())
        return Result::fail("Could not open installer executable: " + exeFile.getFullPathName());

    if (!in.setPosition(static_cast<juce::int64>(footer.payloadOffset)))
        return Result::fail("Failed to seek to embedded payload offset.");

    outZip.getParentDirectory().createDirectory();
    if (outZip.existsAsFile() && !outZip.deleteFile())
        return Result::fail("Could not overwrite temporary payload file: " + outZip.getFullPathName());

    {
        juce::FileOutputStream out(outZip);
        if (!out.openedOk())
            return Result::fail("Could not create temporary payload file: " + outZip.getFullPathName());

        std::vector<std::uint8_t> buffer(1024 * 1024);
        std::uint64_t remaining = footer.payloadSize;
        while (remaining > 0)
        {
            callbacks.waitWhilePaused();
            if (callbacks.cancelled())
            {
                out.flush();
                outZip.deleteFile();
                return Result::cancel();
            }

            const auto chunk = static_cast<int>(juce::jmin<std::uint64_t>(buffer.size(), remaining));
            const int got = in.read(buffer.data(), chunk);
            if (got <= 0)
            {
                outZip.deleteFile();
                return Result::fail("Unexpected EOF while extracting embedded payload.");
            }
            if (!out.write(buffer.data(), static_cast<std::size_t>(got)))
            {
                outZip.deleteFile();
                return Result::fail("Disk write error while extracting embedded payload.");
            }
            remaining -= static_cast<std::uint64_t>(got);
        }
        out.flush();
        if (out.getStatus().failed())
        {
            outZip.deleteFile();
            return Result::fail("Failed to flush extracted payload: " + out.getStatus().getErrorMessage());
        }
    }

    const auto actualSha = computeSha256Hex(outZip, callbacks);
    if (callbacks.cancelled())
    {
        outZip.deleteFile();
        return Result::cancel();
    }

    const auto expectedSha = footer.sha256Hex();
    if (actualSha.isEmpty() || !actualSha.equalsIgnoreCase(expectedSha))
    {
        outZip.deleteFile();
        return Result::fail("Embedded payload SHA-256 verification failed (expected " + expectedSha + ", got " + actualSha + ").");
    }

    return Result::success();
}

Result writePayloadToFile(const juce::File& targetExe, const juce::File& zipFile)
{
    if (!targetExe.existsAsFile())
        return Result::fail("Target executable does not exist: " + targetExe.getFullPathName());
    if (!zipFile.existsAsFile())
        return Result::fail("Payload zip does not exist: " + zipFile.getFullPathName());

    const auto shaHex = computeSha256Hex(zipFile);
    std::array<std::uint8_t, 32> shaBytes {};
    if (!hexToBytes32(shaHex, shaBytes))
        return Result::fail("Failed to compute SHA-256 for payload zip.");

    const std::uint64_t payloadOffset = static_cast<std::uint64_t>(targetExe.getSize());
    const std::uint64_t payloadSize   = static_cast<std::uint64_t>(zipFile.getSize());

    juce::FileOutputStream out(targetExe);
    if (!out.openedOk())
        return Result::fail("Failed to open target file for writing: " + targetExe.getFullPathName());
    out.setPosition(static_cast<juce::int64>(payloadOffset));

    juce::FileInputStream in(zipFile);
    if (!in.openedOk())
        return Result::fail("Failed to open payload zip for reading: " + zipFile.getFullPathName());

    std::vector<std::uint8_t> buf(1024 * 1024);
    std::uint64_t remaining = payloadSize;
    while (remaining > 0)
    {
        const int chunk = static_cast<int>(juce::jmin<std::uint64_t>(buf.size(), remaining));
        const int got = in.read(buf.data(), chunk);
        if (got <= 0)
            return Result::fail("Unexpected EOF reading payload zip.");
        if (!out.write(buf.data(), static_cast<std::size_t>(got)))
            return Result::fail("Failed to write payload bytes to target.");
        remaining -= static_cast<std::uint64_t>(got);
    }

    std::uint8_t footerBuf[kPayloadFooterSize] {};
    std::memcpy(footerBuf, kPayloadMagic, 8);
    writeLE64(footerBuf + 8, payloadOffset);
    writeLE64(footerBuf + 16, payloadSize);
    writeLE32(footerBuf + 24, kPayloadFormatVersion);
    writeLE32(footerBuf + 28, 0u);
    std::memcpy(footerBuf + 32, shaBytes.data(), 32);

    if (!out.write(footerBuf, kPayloadFooterSize))
        return Result::fail("Failed to write MSKPAYL1 footer.");

    out.flush();
    return out.getStatus().wasOk() ? Result::success()
                                   : Result::fail(out.getStatus().getErrorMessage());
}

juce::String computeSha256Bytes(const void* data, std::size_t size)
{
#if JUCE_WINDOWS
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (!BCRYPT_SUCCESS(::BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)))
        return {};

    BCRYPT_HASH_HANDLE hash = nullptr;
    if (!BCRYPT_SUCCESS(::BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0)))
    {
        ::BCryptCloseAlgorithmProvider(alg, 0);
        return {};
    }

    bool ok = true;
    if (size > 0 && data != nullptr)
    {
        const auto* ptr = static_cast<const std::uint8_t*>(data);
        std::size_t remaining = size;
        while (remaining > 0)
        {
            const ULONG chunk = static_cast<ULONG>(juce::jmin<std::size_t>(remaining, 64u * 1024u * 1024u));
            if (!BCRYPT_SUCCESS(::BCryptHashData(hash, const_cast<PUCHAR>(ptr), chunk, 0)))
            {
                ok = false;
                break;
            }
            ptr += chunk;
            remaining -= chunk;
        }
    }

    std::uint8_t digest[32] {};
    if (ok)
        ok = BCRYPT_SUCCESS(::BCryptFinishHash(hash, digest, sizeof(digest), 0));

    ::BCryptDestroyHash(hash);
    ::BCryptCloseAlgorithmProvider(alg, 0);

    if (!ok)
        return {};

    return juce::String::toHexString(digest, static_cast<int>(sizeof(digest)), 0).toLowerCase();
#else
    juce::ignoreUnused(data, size);
    return {};
#endif
}

juce::String computeSha256Hex(const juce::File& file,
                              const Callbacks& callbacks,
                              std::int64_t* bytesReadOut)
{
    if (bytesReadOut != nullptr)
        *bytesReadOut = 0;

    if (!file.existsAsFile())
        return {};

#if JUCE_WINDOWS
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (!BCRYPT_SUCCESS(::BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)))
        return {};

    BCRYPT_HASH_HANDLE hash = nullptr;
    if (!BCRYPT_SUCCESS(::BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0)))
    {
        ::BCryptCloseAlgorithmProvider(alg, 0);
        return {};
    }

    juce::FileInputStream stream(file);
    bool ok = stream.openedOk();
    std::int64_t totalRead = 0;

    if (ok)
    {
        std::vector<std::uint8_t> buf(1024 * 1024);
        while (!stream.isExhausted())
        {
            callbacks.waitWhilePaused();
            if (callbacks.cancelled())
            {
                ok = false;
                break;
            }

            const int got = stream.read(buf.data(), static_cast<int>(buf.size()));
            if (got < 0)
            {
                ok = false;
                break;
            }
            if (got == 0)
                break;
            if (!BCRYPT_SUCCESS(::BCryptHashData(hash, buf.data(), static_cast<ULONG>(got), 0)))
            {
                ok = false;
                break;
            }
            totalRead += got;
        }
    }

    std::uint8_t digest[32] {};
    if (ok)
        ok = BCRYPT_SUCCESS(::BCryptFinishHash(hash, digest, sizeof(digest), 0));

    ::BCryptDestroyHash(hash);
    ::BCryptCloseAlgorithmProvider(alg, 0);

    if (bytesReadOut != nullptr)
        *bytesReadOut = totalRead;

    if (!ok)
        return {};

    return juce::String::toHexString(digest, static_cast<int>(sizeof(digest)), 0).toLowerCase();
#else
    juce::ignoreUnused(callbacks);
    return {};
#endif
}

bool isSafeRelativePath(const juce::String& entryPath)
{
    if (entryPath.isEmpty())
        return false;

    // Reject null bytes and ASCII control characters
    for (int i = 0; i < entryPath.length(); ++i)
    {
        const auto ch = entryPath[i];
        if (ch == 0 || static_cast<unsigned int>(ch) < 0x20u)
            return false;
    }

    // Reject drive letters and NTFS alternate data streams (any ':')
    if (entryPath.containsChar(':'))
        return false;

    // Reject absolute POSIX/Windows/UNC paths
    if (entryPath.startsWithChar('/') || entryPath.startsWithChar('\\'))
        return false;

    const auto normalized = entryPath.replaceCharacter('\\', '/');
    const auto segments = juce::StringArray::fromTokens(normalized, "/", "");

    bool hasRealSegment = false;
    for (const auto& seg : segments)
    {
        if (seg.isEmpty() || seg == ".")
            continue;
        if (seg == "..")
            return false;
        if (seg.endsWithChar(' ') || seg.endsWithChar('.'))
            return false;
        if (isReservedWindowsName(seg))
            return false;
        hasRealSegment = true;
    }

    return hasRealSegment;
}

juce::String normalizeRelativePath(const juce::String& entryPath)
{
    auto normalized = entryPath.replaceCharacter('\\', '/');
    const auto rawSegments = juce::StringArray::fromTokens(normalized, "/", "");
    juce::StringArray clean;
    for (const auto& seg : rawSegments)
    {
        if (seg.isEmpty() || seg == ".")
            continue;
        clean.add(seg);
    }
    return clean.joinIntoString("/");
}

Result extractZipEntriesSafe(const juce::File& zipFile,
                             const juce::File& destDir,
                             const std::function<bool(const juce::String& relativePath)>& filter,
                             const Callbacks& callbacks,
                             int* extractedCountOut,
                             std::int64_t* bytesWrittenOut)
{
    if (extractedCountOut != nullptr)
        *extractedCountOut = 0;
    if (bytesWrittenOut != nullptr)
        *bytesWrittenOut = 0;

    if (!zipFile.existsAsFile())
        return Result::fail("Archive does not exist: " + zipFile.getFullPathName());

    if (!destDir.isDirectory())
    {
        const auto res = destDir.createDirectory();
        if (res.failed() && !destDir.isDirectory())
            return Result::fail("Could not create destination directory: " + destDir.getFullPathName());
    }

    juce::ZipFile zip(zipFile);
    const int numEntries = zip.getNumEntries();
    if (numEntries <= 0)
        return Result::fail("Archive is empty or corrupt: " + zipFile.getFileName());

    std::int64_t totalBytes = 0;
    std::vector<int> selectedIndices;
    selectedIndices.reserve(static_cast<std::size_t>(numEntries));

    for (int i = 0; i < numEntries; ++i)
    {
        const auto* entry = zip.getEntry(i);
        if (entry == nullptr)
            continue;

        const auto rawName = entry->filename;
        if (rawName.endsWithChar('/') || rawName.endsWithChar('\\'))
            continue; // directory entry

        if (!isSafeRelativePath(rawName))
            return Result::fail("Archive rejected unsafe path (zip-slip guard): " + rawName);

        const auto normPath = normalizeRelativePath(rawName);
        if (filter && !filter(normPath))
            continue;

        const auto targetFile = destDir.getChildFile(normPath);
        if (!isPathWithinDirectory(targetFile, destDir))
            return Result::fail("Archive entry escapes destination directory: " + rawName);

        selectedIndices.push_back(i);
        totalBytes += juce::jmax<std::int64_t>(0, entry->uncompressedSize);
    }

    std::int64_t bytesDone = 0;
    int extractedCount = 0;
    const double startTime = juce::Time::getMillisecondCounterHiRes() * 0.001;
    std::vector<std::uint8_t> buf(256 * 1024);

    for (std::size_t idx = 0; idx < selectedIndices.size(); ++idx)
    {
        callbacks.waitWhilePaused();
        if (callbacks.cancelled())
            return Result::cancel();

        const auto* entry = zip.getEntry(selectedIndices[idx]);
        if (entry == nullptr)
            continue;

        const auto normPath = normalizeRelativePath(entry->filename);
        const auto targetFile = destDir.getChildFile(normPath);
        targetFile.getParentDirectory().createDirectory();

        bool skipped = false;
        while (true)
        {
            callbacks.waitWhilePaused();
            if (callbacks.cancelled())
                return Result::cancel();

            std::unique_ptr<juce::InputStream> entryStream(zip.createStreamForEntry(selectedIndices[idx]));
            if (entryStream == nullptr)
                return Result::fail("Failed to read archive entry: " + normPath);

            juce::FileOutputStream out(targetFile);
            if (!out.openedOk())
            {
                if (callbacks.onFileLock)
                {
                    const auto choice = callbacks.onFileLock(targetFile, "File is in use or cannot be overwritten.");
                    if (choice == FileLockChoice::retry)
                        continue;
                    if (choice == FileLockChoice::skip)
                    {
                        callbacks.emitLog(LogLevel::warn, "Skipped locked file: " + normPath);
                        skipped = true;
                        break;
                    }
                    return Result::cancel("Cancelled while waiting for locked file: " + normPath);
                }
                return Result::fail("Could not write file (in use or access denied): " + targetFile.getFullPathName());
            }

            out.setPosition(0);
            if (const auto truncRes = out.truncate(); truncRes.failed())
                return Result::fail("Failed to truncate target file: " + normPath + " (" + truncRes.getErrorMessage() + ")");

            while (!entryStream->isExhausted())
            {
                callbacks.waitWhilePaused();
                if (callbacks.cancelled())
                    return Result::cancel();

                const int got = entryStream->read(buf.data(), static_cast<int>(buf.size()));
                if (got < 0)
                    return Result::fail("Read error extracting archive entry: " + normPath);
                if (got == 0)
                    break;
                if (!out.write(buf.data(), static_cast<std::size_t>(got)))
                    return Result::fail("Write error extracting file: " + normPath);

                bytesDone += got;
                const double elapsed = juce::jmax(0.001, juce::Time::getMillisecondCounterHiRes() * 0.001 - startTime);
                const double pct = totalBytes > 0 ? juce::jlimit(0.0, 100.0, 100.0 * static_cast<double>(bytesDone) / static_cast<double>(totalBytes)) : 0.0;
                const double speed = static_cast<double>(bytesDone) / elapsed;
                const double eta = (speed > 1.0 && totalBytes > bytesDone)
                    ? static_cast<double>(totalBytes - bytesDone) / speed
                    : -1.0;

                callbacks.emitProgress({ pct, 0, 1, "Extracting files", normPath, elapsed, eta, bytesDone, totalBytes });
            }

            out.flush();
            if (out.getStatus().failed())
                return Result::fail("Failed to flush file: " + normPath);
            break;
        }

        if (!skipped)
            ++extractedCount;
    }

    if (extractedCountOut != nullptr)
        *extractedCountOut = extractedCount;
    if (bytesWrittenOut != nullptr)
        *bytesWrittenOut = bytesDone;

    return Result::success();
}

} // namespace PayloadArchive

} // namespace musika::installer
