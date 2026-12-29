// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "InstallerTypes.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>

namespace musika::installer
{

// Matches scripts/pack_installer.py: struct.pack("<8sQQII32s", b"MSKPAYL1", offset, size, 1, 0, sha256)
inline constexpr char kPayloadMagic[8] = { 'M', 'S', 'K', 'P', 'A', 'Y', 'L', '1' };
inline constexpr std::uint32_t kPayloadFormatVersion = 1;
inline constexpr std::size_t kPayloadFooterSize = 64;

struct PayloadFooter
{
    char magic[8] = {};
    std::uint64_t payloadOffset = 0;
    std::uint64_t payloadSize = 0;
    std::uint32_t formatVersion = 0;
    std::uint32_t flags = 0;
    std::array<std::uint8_t, 32> payloadSha256 {};

    bool hasValidMagic() const noexcept;
    juce::String sha256Hex() const;
};

static_assert(sizeof(PayloadFooter) == kPayloadFooterSize, "PayloadFooter must be exactly 64 bytes");

namespace PayloadArchive
{
    // Locates the end of the PE image + our overlay, stopping BEFORE any trailing
    // Authenticode WIN_CERTIFICATE table appended by SignPath Pass-2 signing.
    // Falls back to fileSize for unsigned PEs or non-PE test fixtures.
    std::uint64_t findLogicalOverlayEnd(const juce::File& file);

    // Reads and validates the 64-byte MSKPAYL1 footer at [overlayEnd - 64, overlayEnd).
    std::optional<PayloadFooter> readFooter(const juce::File& file);

    bool hasEmbeddedPayload(const juce::File& file);

    // Extracts the embedded payload ZIP to outZip and verifies its SHA-256 against the footer.
    Result extractEmbeddedPayloadZip(const juce::File& exeFile,
                                     const juce::File& outZip,
                                     const Callbacks& callbacks = {});

    // Appends zipFile + 64-byte MSKPAYL1 footer to targetExe (for unit tests and tooling).
    Result writePayloadToFile(const juce::File& targetExe,
                              const juce::File& zipFile);

    // SHA-256 helpers via Windows CNG BCrypt (lowercase 64-char hex).
    juce::String computeSha256Bytes(const void* data, std::size_t size);
    juce::String computeSha256Hex(const juce::File& file,
                                  const Callbacks& callbacks = {},
                                  std::int64_t* bytesReadOut = nullptr);

    // Rejects zip-slip traversal (".."), leading "/" or "\", drive letters ("C:"),
    // control/null chars, and NTFS alternate data streams (":").
    bool isSafeRelativePath(const juce::String& entryPath);

    // Normalizes a safe archive entry path to forward slashes without leading "./".
    juce::String normalizeRelativePath(const juce::String& entryPath);

    // Safely extracts entries from zipFile into destDir.
    // filter (optional): returns true to extract the normalized relative path.
    Result extractZipEntriesSafe(const juce::File& zipFile,
                                 const juce::File& destDir,
                                 const std::function<bool(const juce::String& relativePath)>& filter = {},
                                 const Callbacks& callbacks = {},
                                 int* extractedCountOut = nullptr,
                                 std::int64_t* bytesWrittenOut = nullptr);
} // namespace PayloadArchive

} // namespace musika::installer
