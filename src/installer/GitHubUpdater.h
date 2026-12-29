// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "InstallerTypes.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace musika::installer
{

struct HttpResponse
{
    int statusCode = 0;
    juce::String body;
    juce::String rateLimitResetHeader;
    juce::String errorMessage;

    bool isRateLimited() const noexcept { return statusCode == 403 || statusCode == 429; }
    bool isSuccess() const noexcept { return statusCode >= 200 && statusCode < 300; }
};

class HttpClient
{
public:
    virtual ~HttpClient() = default;

    virtual HttpResponse getString(const juce::String& url,
                                   const juce::String& acceptHeader = "application/vnd.github+json") = 0;

    virtual Result downloadFile(const juce::String& url,
                                const juce::File& destFile,
                                const Callbacks& callbacks = {}) = 0;
};

class WinHttpClient final : public HttpClient
{
public:
    explicit WinHttpClient(juce::String userAgent = {});
    ~WinHttpClient() override = default;

    HttpResponse getString(const juce::String& url,
                           const juce::String& acceptHeader = "application/vnd.github+json") override;

    Result downloadFile(const juce::String& url,
                        const juce::File& destFile,
                        const Callbacks& callbacks = {}) override;

private:
    juce::String userAgent_;
};

struct WhatsNewCard
{
    juce::String title;
    juce::String summary;
};

struct ReleaseInfo
{
    SemVer version;
    juce::String tagName;
    juce::String name;
    juce::String bodyMarkdown;
    juce::String htmlUrl;
    juce::String publishedAt;
    bool isPrerelease = false;

    juce::String setupExeUrl;
    std::int64_t setupExeSize = 0;
    juce::String setupSha256Url;

    juce::String payloadZipUrl;
    std::int64_t payloadZipSize = 0;
    juce::String payloadSha256Url;

    juce::String manifestUrl;

    std::vector<WhatsNewCard> whatsNewCards;
};

struct ReleaseFetchResult
{
    Result result;
    std::optional<ReleaseInfo> release;
    bool rateLimited = false;
    bool notFound = false;
    bool offline = false;
    juce::String rateLimitResetUtc;
};

class GitHubUpdater
{
public:
    explicit GitHubUpdater(std::shared_ptr<HttpClient> client = nullptr);

    ReleaseFetchResult fetchLatestRelease() const;
    ReleaseFetchResult fetchReleaseByTag(const juce::String& tag) const;

    // Fetches and parses a .sha256 checksum text file from URL.
    Result fetchExpectedSha256(const juce::String& sha256Url,
                               const juce::String& expectedFilename,
                               juce::String& outSha256Hex) const;

    // Downloads url -> destFile and verifies SHA-256 (case-insensitive) when expectedSha256 is non-empty.
    Result downloadAndVerifyFile(const juce::String& url,
                                 const juce::File& destFile,
                                 const juce::String& expectedSha256,
                                 const Callbacks& callbacks = {}) const;

    static std::optional<ReleaseInfo> parseReleaseJson(const juce::String& jsonText,
                                                       juce::String* errorOut = nullptr);

    static std::vector<WhatsNewCard> parseWhatsNewCards(const juce::String& markdown,
                                                        std::size_t maxCards = 4);

    static juce::String parseSha256File(const juce::String& text,
                                        const juce::String& expectedFilename = {});

    static juce::String formatRateLimitMessage(const juce::String& resetHeader);

private:
    ReleaseFetchResult fetchFromUrl(const juce::String& url) const;
    std::shared_ptr<HttpClient> client_;
};

} // namespace musika::installer
