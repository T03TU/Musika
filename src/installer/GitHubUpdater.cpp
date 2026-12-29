// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "GitHubUpdater.h"
#include "PayloadArchive.h"
#include <iterator>
#include <vector>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <winhttp.h>
#endif

namespace musika::installer
{

namespace
{
#if JUCE_WINDOWS
struct WinHttpHandle
{
    HINTERNET h = nullptr;
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : h(handle) {}
    ~WinHttpHandle() { if (h != nullptr) ::WinHttpCloseHandle(h); }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    operator HINTERNET() const noexcept { return h; }
    bool valid() const noexcept { return h != nullptr; }
};

juce::String win32ErrorText(DWORD err)
{
    wchar_t* msg = nullptr;
    const DWORD len = ::FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS,
        ::GetModuleHandleW(L"winhttp.dll"),
        err,
        0,
        reinterpret_cast<LPWSTR>(&msg),
        0,
        nullptr);
    juce::String result;
    if (len > 0 && msg != nullptr)
    {
        result = juce::String(msg, len).trim();
        ::LocalFree(msg);
    }
    if (result.isEmpty())
        result = "WinHTTP error " + juce::String(static_cast<int>(err));
    return result;
}

juce::String queryHeaderString(HINTERNET request, DWORD infoLevel, const wchar_t* customName = nullptr)
{
    DWORD size = 0;
    ::WinHttpQueryHeaders(request, infoLevel, customName, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
    if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0)
        return {};

    std::vector<wchar_t> buf(size / sizeof(wchar_t) + 2, 0);
    if (!::WinHttpQueryHeaders(request, infoLevel, customName, buf.data(), &size, WINHTTP_NO_HEADER_INDEX))
        return {};
    return juce::String(buf.data()).trim();
}

struct ParsedUrl
{
    bool valid = false;
    bool isHttps = true;
    juce::String host;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    juce::String path;
};

ParsedUrl crackUrl(const juce::String& url)
{
    ParsedUrl out;
    URL_COMPONENTS uc {};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[512] {};
    wchar_t pathBuf[4096] {};
    wchar_t extraBuf[4096] {};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));
    uc.lpszExtraInfo = extraBuf;
    uc.dwExtraInfoLength = static_cast<DWORD>(std::size(extraBuf));

    if (!::WinHttpCrackUrl(url.toWideCharPointer(), 0, 0, &uc))
        return out;

    out.isHttps = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    out.host = juce::String(hostBuf);
    out.port = uc.nPort;
    out.path = juce::String(pathBuf) + juce::String(extraBuf);
    if (out.path.isEmpty())
        out.path = "/";
    out.valid = out.host.isNotEmpty() && (uc.nScheme == INTERNET_SCHEME_HTTPS || uc.nScheme == INTERNET_SCHEME_HTTP);
    return out;
}

bool isRedirectStatus(DWORD status) noexcept
{
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

juce::String resolveRedirectUrl(const juce::String& baseUrl, const juce::String& location)
{
    if (location.startsWithIgnoreCase("https://") || location.startsWithIgnoreCase("http://"))
        return location;
    const auto base = crackUrl(baseUrl);
    if (!base.valid)
        return location;
    juce::String origin = (base.isHttps ? "https://" : "http://") + base.host;
    if ((base.isHttps && base.port != 443) || (!base.isHttps && base.port != 80))
        origin << ':' << static_cast<int>(base.port);
    if (location.startsWithChar('/'))
        return origin + location;
    return origin + "/" + location;
}

void configureTls(HINTERNET session)
{
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
   #ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
    protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
   #endif
    ::WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
}
#endif

juce::String stripMarkdownInline(const juce::String& input)
{
    juce::String s = input.trim();

    // Replace markdown links [text](url) with text
    while (true)
    {
        const int openBracket = s.indexOfChar('[');
        if (openBracket < 0)
            break;
        const int closeBracket = s.indexOf(openBracket + 1, "](");
        if (closeBracket < 0)
            break;
        const int closeParen = s.indexOfChar(closeBracket + 2, ')');
        if (closeParen < 0)
            break;
        const auto label = s.substring(openBracket + 1, closeBracket);
        s = s.substring(0, openBracket) + label + s.substring(closeParen + 1);
    }

    s = s.replace("**", "").replace("__", "").replace("`", "");
    return s.trim();
}
} // namespace

// ── WinHttpClient ────────────────────────────────────────────────────────────

WinHttpClient::WinHttpClient(juce::String userAgent)
    : userAgent_(userAgent.isNotEmpty() ? std::move(userAgent)
                                        : ("MusikaSetup/" + juce::String(kCurrentVersion)))
{
}

HttpResponse WinHttpClient::getString(const juce::String& url, const juce::String& acceptHeader)
{
    HttpResponse resp;
#if JUCE_WINDOWS
    WinHttpHandle session(::WinHttpOpen(userAgent_.toWideCharPointer(),
                                        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                        WINHTTP_NO_PROXY_NAME,
                                        WINHTTP_NO_PROXY_BYPASS,
                                        0));
    if (!session.valid())
    {
        resp.errorMessage = "Could not initialize WinHTTP: " + win32ErrorText(::GetLastError());
        return resp;
    }

    ::WinHttpSetTimeouts(session, 10000, 10000, 15000, 20000);
    configureTls(session);

    juce::String currentUrl = url;
    for (int hop = 0; hop < 6; ++hop)
    {
        const auto parsed = crackUrl(currentUrl);
        if (!parsed.valid)
        {
            resp.errorMessage = "Invalid URL: " + currentUrl;
            return resp;
        }
        if (!parsed.isHttps)
        {
            resp.errorMessage = "Refusing insecure non-HTTPS URL: " + currentUrl;
            return resp;
        }

        WinHttpHandle conn(::WinHttpConnect(session, parsed.host.toWideCharPointer(), parsed.port, 0));
        if (!conn.valid())
        {
            resp.errorMessage = win32ErrorText(::GetLastError());
            return resp;
        }

        WinHttpHandle req(::WinHttpOpenRequest(conn,
                                               L"GET",
                                               parsed.path.toWideCharPointer(),
                                               nullptr,
                                               WINHTTP_NO_REFERER,
                                               WINHTTP_DEFAULT_ACCEPT_TYPES,
                                               WINHTTP_FLAG_SECURE));
        if (!req.valid())
        {
            resp.errorMessage = win32ErrorText(::GetLastError());
            return resp;
        }

        // Handle redirects manually to preserve headers and enforce HTTPS.
        DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        ::WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

        const juce::String headers = "Accept: " + acceptHeader + "\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
        if (!::WinHttpSendRequest(req,
                                  headers.toWideCharPointer(),
                                  static_cast<DWORD>(headers.length()),
                                  WINHTTP_NO_REQUEST_DATA,
                                  0,
                                  0,
                                  0)
            || !::WinHttpReceiveResponse(req, nullptr))
        {
            resp.errorMessage = win32ErrorText(::GetLastError());
            return resp;
        }

        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        ::WinHttpQueryHeaders(req,
                              WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                              WINHTTP_HEADER_NAME_BY_INDEX,
                              &statusCode,
                              &statusSize,
                              WINHTTP_NO_HEADER_INDEX);

        if (isRedirectStatus(statusCode))
        {
            const auto loc = queryHeaderString(req, WINHTTP_QUERY_LOCATION);
            if (loc.isEmpty())
            {
                resp.statusCode = static_cast<int>(statusCode);
                resp.errorMessage = "Redirect missing Location header.";
                return resp;
            }
            currentUrl = resolveRedirectUrl(currentUrl, loc);
            continue;
        }

        resp.statusCode = static_cast<int>(statusCode);
        resp.rateLimitResetHeader = queryHeaderString(req, WINHTTP_QUERY_CUSTOM, L"X-RateLimit-Reset");

        juce::MemoryBlock body;
        DWORD avail = 0;
        while (::WinHttpQueryDataAvailable(req, &avail) && avail > 0)
        {
            const auto oldSize = body.getSize();
            body.setSize(oldSize + avail, false);
            DWORD got = 0;
            if (!::WinHttpReadData(req, static_cast<char*>(body.getData()) + oldSize, avail, &got))
            {
                resp.errorMessage = win32ErrorText(::GetLastError());
                return resp;
            }
            if (got < avail)
                body.setSize(oldSize + got, false);
        }

        resp.body = juce::String::fromUTF8(static_cast<const char*>(body.getData()), static_cast<int>(body.getSize()));
        return resp;
    }

    resp.errorMessage = "Too many HTTP redirects.";
    return resp;
#else
    juce::ignoreUnused(url, acceptHeader);
    resp.errorMessage = "WinHTTP is only available on Windows.";
    return resp;
#endif
}

Result WinHttpClient::downloadFile(const juce::String& url,
                                   const juce::File& destFile,
                                   const Callbacks& callbacks)
{
#if JUCE_WINDOWS
    WinHttpHandle session(::WinHttpOpen(userAgent_.toWideCharPointer(),
                                        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                        WINHTTP_NO_PROXY_NAME,
                                        WINHTTP_NO_PROXY_BYPASS,
                                        0));
    if (!session.valid())
        return Result::fail("Could not initialize WinHTTP: " + win32ErrorText(::GetLastError()));

    ::WinHttpSetTimeouts(session, 10000, 10000, 15000, 60000);
    configureTls(session);

    juce::String currentUrl = url;
    for (int hop = 0; hop < 8; ++hop)
    {
        callbacks.waitWhilePaused();
        if (callbacks.cancelled())
            return Result::cancel();

        const auto parsed = crackUrl(currentUrl);
        if (!parsed.valid)
            return Result::fail("Invalid download URL: " + currentUrl);
        if (!parsed.isHttps)
            return Result::fail("Refusing insecure non-HTTPS download URL.");

        WinHttpHandle conn(::WinHttpConnect(session, parsed.host.toWideCharPointer(), parsed.port, 0));
        if (!conn.valid())
            return Result::fail(win32ErrorText(::GetLastError()));

        WinHttpHandle req(::WinHttpOpenRequest(conn,
                                               L"GET",
                                               parsed.path.toWideCharPointer(),
                                               nullptr,
                                               WINHTTP_NO_REFERER,
                                               WINHTTP_DEFAULT_ACCEPT_TYPES,
                                               WINHTTP_FLAG_SECURE));
        if (!req.valid())
            return Result::fail(win32ErrorText(::GetLastError()));

        DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        ::WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

        if (!::WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
            || !::WinHttpReceiveResponse(req, nullptr))
        {
            return Result::fail(win32ErrorText(::GetLastError()));
        }

        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        ::WinHttpQueryHeaders(req,
                              WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                              WINHTTP_HEADER_NAME_BY_INDEX,
                              &statusCode,
                              &statusSize,
                              WINHTTP_NO_HEADER_INDEX);

        if (isRedirectStatus(statusCode))
        {
            const auto loc = queryHeaderString(req, WINHTTP_QUERY_LOCATION);
            if (loc.isEmpty())
                return Result::fail("Download redirect missing Location header.");
            currentUrl = resolveRedirectUrl(currentUrl, loc);
            continue;
        }

        if (statusCode == 403 || statusCode == 429)
        {
            const auto reset = queryHeaderString(req, WINHTTP_QUERY_CUSTOM, L"X-RateLimit-Reset");
            return Result::fail(GitHubUpdater::formatRateLimitMessage(reset));
        }

        if (statusCode < 200 || statusCode >= 300)
            return Result::fail("Download failed with HTTP status " + juce::String(static_cast<int>(statusCode)));

        const auto contentLengthStr = queryHeaderString(req, WINHTTP_QUERY_CONTENT_LENGTH);
        const std::int64_t totalBytes = contentLengthStr.isNotEmpty() ? contentLengthStr.getLargeIntValue() : 0;

        destFile.getParentDirectory().createDirectory();
        const auto partFile = destFile.getSiblingFile(destFile.getFileName() + ".part");
        if (partFile.existsAsFile())
            partFile.deleteFile();

        {
            juce::FileOutputStream out(partFile);
            if (!out.openedOk())
                return Result::fail("Could not create download temp file: " + partFile.getFullPathName());

            std::vector<std::uint8_t> buf(64 * 1024);
            std::int64_t bytesDone = 0;
            const double startTime = juce::Time::getMillisecondCounterHiRes() * 0.001;

            while (true)
            {
                callbacks.waitWhilePaused();
                if (callbacks.cancelled())
                {
                    out.flush();
                    partFile.deleteFile();
                    return Result::cancel();
                }

                DWORD avail = 0;
                if (!::WinHttpQueryDataAvailable(req, &avail))
                {
                    partFile.deleteFile();
                    return Result::fail(win32ErrorText(::GetLastError()));
                }
                if (avail == 0)
                    break;

                const DWORD toRead = juce::jmin<DWORD>(avail, static_cast<DWORD>(buf.size()));
                DWORD got = 0;
                if (!::WinHttpReadData(req, buf.data(), toRead, &got))
                {
                    partFile.deleteFile();
                    return Result::fail(win32ErrorText(::GetLastError()));
                }
                if (got == 0)
                    break;

                if (!out.write(buf.data(), static_cast<std::size_t>(got)))
                {
                    partFile.deleteFile();
                    return Result::fail("Disk write error while downloading update.");
                }

                bytesDone += static_cast<std::int64_t>(got);
                const double elapsed = juce::jmax(0.001, juce::Time::getMillisecondCounterHiRes() * 0.001 - startTime);
                const double pct = totalBytes > 0
                    ? juce::jlimit(0.0, 100.0, 100.0 * static_cast<double>(bytesDone) / static_cast<double>(totalBytes))
                    : 0.0;
                const double speed = static_cast<double>(bytesDone) / elapsed;
                const double eta = (speed > 1.0 && totalBytes > bytesDone)
                    ? static_cast<double>(totalBytes - bytesDone) / speed
                    : -1.0;

                callbacks.emitProgress({ pct, 0, 1, "Downloading from GitHub", destFile.getFileName(), elapsed, eta, bytesDone, totalBytes });
            }

            out.flush();
            if (out.getStatus().failed())
            {
                partFile.deleteFile();
                return Result::fail("Failed to finalize downloaded file: " + out.getStatus().getErrorMessage());
            }
        }

        if (destFile.existsAsFile() && !destFile.deleteFile())
        {
            partFile.deleteFile();
            return Result::fail("Could not replace destination file: " + destFile.getFullPathName());
        }
        if (!partFile.moveFileTo(destFile))
        {
            partFile.deleteFile();
            return Result::fail("Failed to move downloaded file into place.");
        }

        return Result::success();
    }

    return Result::fail("Too many HTTP redirects while downloading file.");
#else
    juce::ignoreUnused(url, destFile, callbacks);
    return Result::fail("WinHTTP is only available on Windows.");
#endif
}

// ── GitHubUpdater ────────────────────────────────────────────────────────────

GitHubUpdater::GitHubUpdater(std::shared_ptr<HttpClient> client)
    : client_(client ? std::move(client) : std::make_shared<WinHttpClient>())
{
}

ReleaseFetchResult GitHubUpdater::fetchLatestRelease() const
{
    return fetchFromUrl(juce::String(kGitHubApiBase) + "/releases/latest");
}

ReleaseFetchResult GitHubUpdater::fetchReleaseByTag(const juce::String& tag) const
{
    const auto cleanTag = tag.trim();
    if (cleanTag.isEmpty())
    {
        ReleaseFetchResult r;
        r.result = Result::fail("Release tag cannot be empty.");
        return r;
    }
    if (cleanTag.containsAnyOf("/\\?#") || cleanTag.contains(".."))
    {
        ReleaseFetchResult r;
        r.result = Result::fail("Invalid release tag characters: " + cleanTag);
        return r;
    }
    return fetchFromUrl(juce::String(kGitHubApiBase) + "/releases/tags/" + cleanTag);
}

ReleaseFetchResult GitHubUpdater::fetchFromUrl(const juce::String& url) const
{
    ReleaseFetchResult out;
    const auto resp = client_->getString(url, "application/vnd.github+json");

    if (resp.isRateLimited())
    {
        out.rateLimited = true;
        out.rateLimitResetUtc = resp.rateLimitResetHeader;
        out.result = Result::fail(formatRateLimitMessage(resp.rateLimitResetHeader));
        return out;
    }

    if (resp.statusCode == 404)
    {
        out.notFound = true;
        out.result = Result::fail("Release not found on GitHub (" + url + ").");
        return out;
    }

    if (resp.statusCode == 0)
    {
        out.offline = true;
        out.result = Result::fail(resp.errorMessage.isNotEmpty()
                                      ? ("Unable to reach GitHub: " + resp.errorMessage)
                                      : "Unable to reach GitHub. Check your internet connection.");
        return out;
    }

    if (!resp.isSuccess())
    {
        out.result = Result::fail("GitHub API returned HTTP " + juce::String(resp.statusCode)
                                  + (resp.errorMessage.isNotEmpty() ? (": " + resp.errorMessage) : ""));
        return out;
    }

    juce::String parseErr;
    auto info = parseReleaseJson(resp.body, &parseErr);
    if (!info)
    {
        out.result = Result::fail("Failed to parse GitHub release metadata: " + parseErr);
        return out;
    }

    out.release = std::move(info);
    out.result = Result::success();
    return out;
}

Result GitHubUpdater::fetchExpectedSha256(const juce::String& sha256Url,
                                          const juce::String& expectedFilename,
                                          juce::String& outSha256Hex) const
{
    outSha256Hex.clear();
    if (sha256Url.isEmpty())
        return Result::fail("No SHA-256 checksum URL available for this release asset.");

    const auto resp = client_->getString(sha256Url, "text/plain");
    if (resp.isRateLimited())
        return Result::fail(formatRateLimitMessage(resp.rateLimitResetHeader));
    if (!resp.isSuccess())
        return Result::fail("Could not fetch SHA-256 checksum file (HTTP " + juce::String(resp.statusCode) + ").");

    outSha256Hex = parseSha256File(resp.body, expectedFilename);
    if (outSha256Hex.isEmpty())
        return Result::fail("Checksum file did not contain a valid SHA-256 hash.");

    return Result::success();
}

Result GitHubUpdater::downloadAndVerifyFile(const juce::String& url,
                                            const juce::File& destFile,
                                            const juce::String& expectedSha256,
                                            const Callbacks& callbacks) const
{
    const auto dlRes = client_->downloadFile(url, destFile, callbacks);
    if (!dlRes.ok)
        return dlRes;

    if (expectedSha256.trim().isNotEmpty())
    {
        const auto actual = PayloadArchive::computeSha256Hex(destFile, callbacks);
        if (callbacks.cancelled())
        {
            destFile.deleteFile();
            return Result::cancel();
        }
        if (actual.isEmpty() || !actual.equalsIgnoreCase(expectedSha256.trim()))
        {
            destFile.deleteFile();
            return Result::fail("SHA-256 mismatch for " + destFile.getFileName()
                                + " (expected " + expectedSha256.trim().toLowerCase()
                                + ", got " + actual + ").");
        }
    }

    return Result::success();
}

std::optional<ReleaseInfo> GitHubUpdater::parseReleaseJson(const juce::String& jsonText,
                                                           juce::String* errorOut)
{
    juce::var parsed;
    const auto res = juce::JSON::parse(jsonText, parsed);
    if (res.failed() || !parsed.isObject())
    {
        if (errorOut != nullptr)
            *errorOut = res.failed() ? res.getErrorMessage() : "Expected JSON object.";
        return std::nullopt;
    }

    auto* obj = parsed.getDynamicObject();
    ReleaseInfo info;
    info.tagName      = obj->getProperty("tag_name").toString().trim();
    info.version      = SemVer::parse(info.tagName);
    info.name         = obj->getProperty("name").toString().trim();
    info.bodyMarkdown = obj->getProperty("body").toString();
    info.htmlUrl      = obj->getProperty("html_url").toString().trim();
    info.publishedAt  = obj->getProperty("published_at").toString().trim();
    info.isPrerelease = static_cast<bool>(obj->getProperty("prerelease"));

    if (info.tagName.isEmpty())
    {
        if (errorOut != nullptr)
            *errorOut = "Release JSON missing 'tag_name'.";
        return std::nullopt;
    }

    if (info.htmlUrl.isEmpty())
        info.htmlUrl = juce::String(kGitHubUrl) + "/releases/tag/" + info.tagName;

    const auto assetsVar = obj->getProperty("assets");
    if (assetsVar.isArray())
    {
        for (const auto& a : *assetsVar.getArray())
        {
            if (!a.isObject())
                continue;
            auto* ao = a.getDynamicObject();
            const auto name = ao->getProperty("name").toString().toLowerCase();
            const auto dlUrl = ao->getProperty("browser_download_url").toString().trim();
            const auto size = static_cast<std::int64_t>(ao->getProperty("size"));

            if (name.endsWith("-setup.exe"))
            {
                info.setupExeUrl = dlUrl;
                info.setupExeSize = size;
            }
            else if (name.endsWith("-setup.exe.sha256"))
            {
                info.setupSha256Url = dlUrl;
            }
            else if (name.endsWith("-payload.zip"))
            {
                info.payloadZipUrl = dlUrl;
                info.payloadZipSize = size;
            }
            else if (name.endsWith("-payload.zip.sha256"))
            {
                info.payloadSha256Url = dlUrl;
            }
            else if (name.endsWith("-manifest.json") || name == "manifest.json")
            {
                info.manifestUrl = dlUrl;
            }
        }
    }

    info.whatsNewCards = parseWhatsNewCards(info.bodyMarkdown, 4);
    return info;
}

std::vector<WhatsNewCard> GitHubUpdater::parseWhatsNewCards(const juce::String& markdown,
                                                            std::size_t maxCards)
{
    std::vector<WhatsNewCard> cards;
    if (maxCards == 0 || markdown.trim().isEmpty())
        return cards;

    juce::StringArray lines;
    lines.addLines(markdown.replace("\r\n", "\n"));

    juce::String currentSection;
    for (const auto& rawLine : lines)
    {
        if (cards.size() >= maxCards)
            break;

        const auto line = rawLine.trim();
        if (line.isEmpty())
            continue;

        if (line.startsWith("#"))
        {
            int hashes = 0;
            while (hashes < line.length() && line[hashes] == '#')
                ++hashes;
            currentSection = stripMarkdownInline(line.substring(hashes));
            continue;
        }

        if (line.startsWith("- ") || line.startsWith("* "))
        {
            const auto content = line.substring(2).trim();
            WhatsNewCard card;

            // Match "- **Title:** Summary" or "- **Title** - Summary"
            if (content.startsWith("**"))
            {
                const int endBold = content.indexOf(2, "**");
                if (endBold > 2)
                {
                    card.title = content.substring(2, endBold).trim();
                    auto rest = content.substring(endBold + 2).trim();
                    if (rest.startsWithChar(':') || rest.startsWithChar('-'))
                        rest = rest.substring(1).trim();
                    else if (rest.startsWith(juce::String::fromUTF8("\xe2\x80\x94")) || rest.startsWith(juce::String::fromUTF8("\xe2\x80\x93")))
                        rest = rest.substring(1).trim();
                    if (card.title.endsWithChar(':'))
                        card.title = card.title.dropLastCharacters(1).trim();
                    card.summary = stripMarkdownInline(rest);
                }
            }

            if (card.title.isEmpty())
            {
                const auto clean = stripMarkdownInline(content);
                const int colon = clean.indexOfChar(':');
                if (colon > 2 && colon < 44)
                {
                    card.title = clean.substring(0, colon).trim();
                    card.summary = clean.substring(colon + 1).trim();
                }
                else
                {
                    card.title = currentSection.isNotEmpty() ? currentSection : juce::String("Highlight");
                    card.summary = clean;
                }
            }

            if (card.summary.length() > 140)
                card.summary = card.summary.substring(0, 137).trimEnd() + "...";

            if (card.title.isNotEmpty() || card.summary.isNotEmpty())
                cards.push_back(std::move(card));
        }
    }

    return cards;
}

juce::String GitHubUpdater::parseSha256File(const juce::String& text,
                                            const juce::String& expectedFilename)
{
    juce::StringArray lines;
    lines.addLines(text.replace("\r\n", "\n"));

    juce::String bareHash;
    const auto targetBase = expectedFilename.containsAnyOf("/\\")
        ? juce::File::createFileWithoutCheckingPath(expectedFilename).getFileName().toLowerCase()
        : expectedFilename.trim().toLowerCase();

    for (const auto& rawLine : lines)
    {
        const auto line = rawLine.trim();
        if (line.length() < 64)
            continue;

        const auto hash = line.substring(0, 64).toLowerCase();
        if (!hash.containsOnly("0123456789abcdef"))
            continue;

        auto rest = line.substring(64).trim();
        if (rest.isEmpty())
        {
            if (targetBase.isEmpty())
                return hash;
            if (bareHash.isEmpty())
                bareHash = hash;
            continue;
        }

        if (targetBase.isEmpty())
            continue;

        if (rest.startsWithChar('*'))
            rest = rest.substring(1).trim();
        const auto lineFile = rest.fromLastOccurrenceOf("/", false, false)
                                  .fromLastOccurrenceOf("\\", false, false)
                                  .trim()
                                  .toLowerCase();
        if (lineFile == targetBase)
            return hash;
    }

    return bareHash;
}

juce::String GitHubUpdater::formatRateLimitMessage(const juce::String& resetHeader)
{
    if (resetHeader.trim().isNotEmpty() && resetHeader.trim().containsOnly("0123456789"))
    {
        const auto epochSec = resetHeader.trim().getLargeIntValue();
        const juce::Time resetTime(epochSec * 1000LL);
        const auto now = juce::Time::getCurrentTime();
        const auto mins = juce::jmax<std::int64_t>(1, (resetTime.toMilliseconds() - now.toMilliseconds() + 59999) / 60000);
        return "GitHub API rate limit reached. Try again in about " + juce::String(mins)
             + " min (" + resetTime.formatted("%H:%M") + " local time).";
    }
    return "GitHub API rate limit reached. Please wait a few minutes and retry.";
}

} // namespace musika::installer
