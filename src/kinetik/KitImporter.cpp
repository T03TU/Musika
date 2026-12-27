// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "KitImporter.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <map>
#include <optional>
#include <unordered_set>
#include <vector>

namespace musika::kinetik
{
namespace
{
bool isDigitChar(char c) noexcept
{
    return c >= '0' && c <= '9';
}

bool isAlphaChar(char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

std::vector<std::string> tokenizeLower(std::string_view text)
{
    std::vector<std::string> tokens;
    std::string current;
    for (unsigned char uc : text)
    {
        const char c = static_cast<char>(std::tolower(uc));
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
        {
            current.push_back(c);
        }
        else if (!current.empty())
        {
            tokens.push_back(std::move(current));
            current.clear();
        }
    }
    if (!current.empty())
        tokens.push_back(std::move(current));
    return tokens;
}

// Splits camelCase / letter-digit boundaries lightly for keyword checks (e.g. "Kick01" -> "kick", "01")
std::vector<std::string> splitAlphaTokens(const std::vector<std::string>& rawTokens)
{
    std::vector<std::string> out;
    for (const auto& t : rawTokens)
    {
        out.push_back(t);
        std::string alpha;
        for (char c : t)
        {
            if (isAlphaChar(c))
                alpha.push_back(c);
            else if (!alpha.empty())
            {
                if (alpha != t)
                    out.push_back(alpha);
                alpha.clear();
            }
        }
        if (!alpha.empty() && alpha != t)
            out.push_back(std::move(alpha));
    }
    return out;
}

bool hasLoopOrBpmSignal(std::string_view text)
{
    const auto tokens = tokenizeLower(text);
    for (std::size_t i = 0; i < tokens.size(); ++i)
    {
        const auto& t = tokens[i];
        if (t == "loop" || t == "loops" || t == "looped")
            return true;

        // Embedded "bpm" token with neighboring digits, or "<num>bpm" / "bpm<num>"
        if (t == "bpm")
            return true;

        if (t.size() >= 4 && t.ends_with("bpm"))
        {
            bool allDigits = true;
            for (std::size_t k = 0; k + 3 < t.size(); ++k)
                allDigits = allDigits && isDigitChar(t[k]);
            if (allDigits)
                return true;
        }
        if (t.size() >= 4 && t.starts_with("bpm"))
        {
            bool allDigits = true;
            for (std::size_t k = 3; k < t.size(); ++k)
                allDigits = allDigits && isDigitChar(t[k]);
            if (allDigits)
                return true;
        }

        // Substring check for compound words like "drumloop" / "toploop" / "hihatloop"
        if (t.find("loop") != std::string::npos && t != "blooper")
            return true;
    }
    return false;
}

bool isMetaFilename(const juce::String& name)
{
    const auto lower = name.toLowerCase();
    if (lower == ".ds_store" || lower == "thumbs.db" || lower == "desktop.ini")
        return true;
    if (lower.startsWith("._"))
        return true;
    if (lower.endsWith(".mid") || lower.endsWith(".midi"))
        return true;
    return false;
}

bool isPathInsideRoot(const std::filesystem::path& candidate, const std::filesystem::path& root)
{
    std::error_code ec;
    const auto rel = std::filesystem::relative(candidate, root, ec);
    if (ec || rel.empty())
        return false;
    const auto first = *rel.begin();
    if (first == "..")
        return false;
    return true;
}

std::optional<PadCategory> matchSingleTokenCategory(const std::string& tok)
{
    if (tok == "kick" || tok == "kicks" || tok == "kik" || tok == "kiks" || tok == "bd" || tok == "kck" || tok == "bassdrum")
        return PadCategory::kick;
    if (tok == "808" || tok == "808s" || tok == "sub" || tok == "subs" || tok == "subbass")
        return PadCategory::sub808;
    if (tok == "snare" || tok == "snares" || tok == "snr" || tok == "sd")
        return PadCategory::snare;
    if (tok == "clap" || tok == "claps" || tok == "clp")
        return PadCategory::clap;
    if (tok == "chh" || tok == "closedhat" || tok == "closedhh" || tok == "closedhihat" || tok == "clhat" || tok == "clhh")
        return PadCategory::closedHat;
    if (tok == "ohh" || tok == "openhat" || tok == "openhh" || tok == "openhihat" || tok == "ophat" || tok == "ophh")
        return PadCategory::openHat;
    if (tok == "crash" || tok == "crashes")
        return PadCategory::crash;
    if (tok == "ride" || tok == "rides")
        return PadCategory::ride;
    if (tok == "rim" || tok == "rims" || tok == "rimshot" || tok == "rimshots" || tok == "sidestick")
        return PadCategory::rim;
    if (tok == "tom" || tok == "toms")
        return PadCategory::tom;
    if (tok == "perc" || tok == "percs" || tok == "percussion" || tok == "shaker" || tok == "shakers"
        || tok == "cowbell" || tok == "conga" || tok == "congas" || tok == "bongo" || tok == "bongos"
        || tok == "tamb" || tok == "tambourine" || tok == "clave" || tok == "claves" || tok == "snap"
        || tok == "snaps" || tok == "triangle" || tok == "guiro" || tok == "cabasa" || tok == "woodblock")
        return PadCategory::perc;
    if (tok == "fx" || tok == "sfx" || tok == "riser" || tok == "risers" || tok == "siren" || tok == "sirens"
        || tok == "scratch" || tok == "scratches" || tok == "vocal" || tok == "vocals" || tok == "vox"
        || tok == "chant" || tok == "stomp" || tok == "stomps" || tok == "impact" || tok == "impacts"
        || tok == "sweep" || tok == "downlifter" || tok == "uplifter" || tok == "laser" || tok == "zap")
        return PadCategory::fx;
    return std::nullopt;
}

bool isDrumCoreKeyword(const std::string& tok)
{
    if (matchSingleTokenCategory(tok).has_value())
        return true;
    return tok == "hat" || tok == "hats" || tok == "hh" || tok == "hihat" || tok == "hihats"
        || tok == "closed" || tok == "open" || tok == "cymbal" || tok == "cymbals" || tok == "foley"
        || tok == "hit" || tok == "hits" || tok == "shot" || tok == "shots";
}

struct CategoryMatch
{
    std::optional<PadCategory> category;
    std::vector<PadCategory> allMatches;
    bool genericHat { false };
};

void addUnique(std::vector<PadCategory>& list, PadCategory cat)
{
    if (std::find(list.begin(), list.end(), cat) == list.end())
        list.push_back(cat);
}

CategoryMatch analyzeTokens(std::string_view text)
{
    CategoryMatch result;
    const auto baseTokens = tokenizeLower(text);
    const auto tokens = splitAlphaTokens(baseTokens);

    bool sawClosedWord = false;
    bool sawOpenWord = false;
    bool sawGenericHat = false;

    for (std::size_t i = 0; i < baseTokens.size(); ++i)
    {
        const auto& t = baseTokens[i];
        if (t == "closed" || t == "close" || t == "cl"
            || ((t == "tight" || t == "short") && i + 1 < baseTokens.size()
                && (baseTokens[i + 1] == "hat" || baseTokens[i + 1] == "hh" || baseTokens[i + 1] == "hihat")))
            sawClosedWord = true;
        if (t == "open" || t == "op")
            sawOpenWord = true;
        if (t == "hat" || t == "hats" || t == "hh" || t == "hihat" || t == "hihats")
            sawGenericHat = true;
        if (i + 1 < baseTokens.size() && baseTokens[i] == "hi" && (baseTokens[i + 1] == "hat" || baseTokens[i + 1] == "hats"))
            sawGenericHat = true;
    }

    // Explicit multi-token hat classification first
    if (sawGenericHat && sawOpenWord && !sawClosedWord)
        addUnique(result.allMatches, PadCategory::openHat);
    else if (sawGenericHat && sawClosedWord && !sawOpenWord)
        addUnique(result.allMatches, PadCategory::closedHat);
    else if (sawGenericHat && sawOpenWord && sawClosedWord)
    {
        addUnique(result.allMatches, PadCategory::closedHat);
        addUnique(result.allMatches, PadCategory::openHat);
    }

    for (const auto& t : tokens)
    {
        if (auto cat = matchSingleTokenCategory(t))
            addUnique(result.allMatches, *cat);
    }

    // Generic "hat" / "hihat" without closed/open qualifier
    if (sawGenericHat
        && std::find(result.allMatches.begin(), result.allMatches.end(), PadCategory::closedHat) == result.allMatches.end()
        && std::find(result.allMatches.begin(), result.allMatches.end(), PadCategory::openHat) == result.allMatches.end())
    {
        result.genericHat = true;
        addUnique(result.allMatches, PadCategory::closedHat);
    }

    if (!result.allMatches.empty())
        result.category = result.allMatches.front();
    return result;
}

bool isNoteSuffixToken(const juce::String& tok)
{
    const auto s = tok.trim();
    if (s.isEmpty() || s.length() > 3)
        return false;
    const auto c0 = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    if (c0 < 'A' || c0 > 'G')
        return false;
    int idx = 1;
    if (idx < s.length() && (s[idx] == '#' || s[idx] == 'b' || s[idx] == 'B'))
        ++idx;
    if (idx < s.length() && (s[idx] == 'm' || s[idx] == 'M'))
        ++idx;
    if (idx < s.length() && s[idx] >= '0' && s[idx] <= '8')
        ++idx;
    return idx == s.length();
}

struct CategoryInference
{
    PadCategory category { PadCategory::custom };
    MatchConfidence confidence { MatchConfidence::unrecognized };
    std::vector<PadCategory> candidates;
    juce::String reason;
};

CategoryInference inferCategory(const juce::String& displayName,
                                const juce::String& rawStem,
                                const std::vector<juce::String>& parentFolders)
{
    CategoryInference out;
    const auto fileMatch = analyzeTokens(displayName.toStdString());
    CategoryMatch rawMatch;
    if (!fileMatch.category.has_value())
        rawMatch = analyzeTokens(rawStem.toStdString());
    const auto& effectiveFile = fileMatch.category.has_value() ? fileMatch : rawMatch;

    // Combine parent subfolder signals (nearest parent first)
    std::optional<PadCategory> folderCat;
    std::vector<PadCategory> folderCandidates;
    bool folderGenericHat = false;
    for (auto it = parentFolders.rbegin(); it != parentFolders.rend(); ++it)
    {
        const auto fm = analyzeTokens(it->toStdString());
        if (fm.category.has_value())
        {
            if (!folderCat.has_value())
                folderCat = fm.category;
            folderGenericHat = folderGenericHat || fm.genericHat;
            for (const auto c : fm.allMatches)
                addUnique(folderCandidates, c);
        }
    }

    // Multiple distinct categories inside the filename itself (e.g. "Kick Snare Hit")
    if (effectiveFile.allMatches.size() > 1)
    {
        out.category = effectiveFile.allMatches.front();
        out.confidence = MatchConfidence::ambiguous;
        out.candidates = effectiveFile.allMatches;
        out.reason = "Filename matches multiple categories";
        return out;
    }

    if (effectiveFile.category.has_value() && folderCat.has_value())
    {
        if (*effectiveFile.category == *folderCat)
        {
            out.category = *effectiveFile.category;
            out.confidence = effectiveFile.genericHat ? MatchConfidence::medium : MatchConfidence::high;
            return out;
        }
        // Closed/Open hat refinement: filename says "Open HH" inside "Hihats/" folder -> trust filename!
        if ((*effectiveFile.category == PadCategory::openHat || *effectiveFile.category == PadCategory::closedHat)
            && (*folderCat == PadCategory::closedHat && folderGenericHat))
        {
            out.category = *effectiveFile.category;
            out.confidence = MatchConfidence::high;
            return out;
        }
        // Filename explicitly says "closed" or "open" inside opposite folder, or totally conflicting categories
        out.category = *effectiveFile.category;
        out.confidence = MatchConfidence::ambiguous;
        out.candidates.push_back(*effectiveFile.category);
        addUnique(out.candidates, *folderCat);
        out.reason = juce::String("Filename suggests ") + categoryName(*effectiveFile.category)
                   + " but folder suggests " + categoryName(*folderCat);
        return out;
    }

    if (effectiveFile.category.has_value())
    {
        out.category = *effectiveFile.category;
        out.confidence = effectiveFile.genericHat ? MatchConfidence::medium : MatchConfidence::high;
        return out;
    }

    if (folderCat.has_value())
    {
        if (folderCandidates.size() > 1)
        {
            out.category = *folderCat;
            out.confidence = MatchConfidence::ambiguous;
            out.candidates = folderCandidates;
            out.reason = "Parent folder matches multiple categories";
            return out;
        }
        out.category = *folderCat;
        out.confidence = MatchConfidence::medium;
        return out;
    }

    out.category = PadCategory::custom;
    out.confidence = MatchConfidence::unrecognized;
    out.reason = "No matching drum category token in filename or folder";
    return out;
}

std::filesystem::path toFsPath(const juce::String& s)
{
#if JUCE_WINDOWS
    return std::filesystem::path(s.toWideCharPointer());
#else
    return std::filesystem::path(s.toStdString());
#endif
}

juce::String fromFsPath(const std::filesystem::path& p)
{
#if JUCE_WINDOWS
    return juce::String(p.c_str());
#else
    return juce::String::fromUTF8(p.c_str());
#endif
}

void collectFilesRecursive(const juce::File& dir,
                           const std::filesystem::path& rootCanonical,
                           int depth,
                           std::size_t& visitedCount,
                           int& skippedLoops,
                           int& skippedMeta,
                           std::vector<juce::File>& outAudioFiles)
{
    if (depth > maxScanDepth || visitedCount >= maxScannedFiles)
        return;

    std::error_code ec;
    const auto dirPath = toFsPath(dir.getFullPathName());
    std::filesystem::directory_iterator it(dirPath, std::filesystem::directory_options::skip_permission_denied, ec);
    if (ec)
        return;

    const std::filesystem::directory_iterator end;
    for (; it != end; it.increment(ec))
    {
        if (ec)
        {
            ec.clear();
            break;
        }
        const auto& entry = *it;
        if (visitedCount >= maxScannedFiles)
            break;

        const auto entryStatus = entry.symlink_status(ec);
        if (ec)
        {
            ec.clear();
            continue;
        }

        const bool isSymlink = std::filesystem::is_symlink(entryStatus);
        auto resolved = entry.path();
        if (isSymlink)
        {
            resolved = std::filesystem::weakly_canonical(entry.path(), ec);
            if (ec || !isPathInsideRoot(resolved, rootCanonical))
            {
                ec.clear();
                ++skippedMeta;
                continue;
            }
        }
        else
        {
            resolved = std::filesystem::weakly_canonical(entry.path(), ec);
            if (ec || !isPathInsideRoot(resolved, rootCanonical))
            {
                ec.clear();
                ++skippedMeta;
                continue;
            }
        }

        const juce::File jFile(fromFsPath(resolved));
        const auto name = jFile.getFileName();

        if (entry.is_directory(ec) && !ec)
        {
            if (name.startsWith(".") || name == "__MACOSX")
            {
                ++skippedMeta;
                continue;
            }
            if (hasLoopOrBpmSignal(name.toStdString()))
            {
                ++skippedLoops;
                continue;
            }
            collectFilesRecursive(jFile, rootCanonical, depth + 1, visitedCount, skippedLoops, skippedMeta, outAudioFiles);
            continue;
        }
        ec.clear();

        ++visitedCount;

        if (isMetaFilename(name))
        {
            ++skippedMeta;
            continue;
        }

        if (!isSupportedAudioFile(jFile))
        {
            ++skippedMeta;
            continue;
        }

        if (isMetaOrLoopPath(jFile, juce::File(fromFsPath(rootCanonical))))
        {
            ++skippedLoops;
            continue;
        }

        const auto fileSize = jFile.getSize();
        if (fileSize <= 0 || fileSize > maxSampleFileBytes)
        {
            ++skippedMeta;
            continue;
        }

        outAudioFiles.push_back(jFile);
    }
}

void assignCategoryToPads(Patch& patch,
                          const std::vector<SampleVariant>& variants,
                          const std::vector<int>& padIndices,
                          int& mappedVariants)
{
    if (variants.empty())
        return;

    for (std::size_t slot = 0; slot < padIndices.size(); ++slot)
    {
        const int padIdx = padIndices[slot];
        if (padIdx < 0 || padIdx >= totalPads)
            continue;

        // Primary pad (slot 0) always gets all variants; secondary/alt pads only take over
        // when there are enough variants to offer a distinct starting selection.
        if (slot > 0 && variants.size() <= slot)
            continue;

        auto& pad = patch.pads[static_cast<std::size_t>(padIdx)];
        pad.variants = variants;
        pad.selectedVariantIndex = static_cast<int>(slot);
        pad.isFallbackDefault = false;
        if (slot == 0)
            mappedVariants += static_cast<int>(variants.size());
    }
}
} // namespace

bool isSupportedAudioFile(const juce::File& file)
{
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".flac" || ext == ".ogg" || ext == ".aif" || ext == ".aiff";
}

bool isMetaOrLoopPath(const juce::File& file, const juce::File& rootFolder)
{
    if (isMetaFilename(file.getFileName()))
        return true;

    if (hasLoopOrBpmSignal(file.getFileNameWithoutExtension().toStdString()))
        return true;

    const auto rel = file.getRelativePathFrom(rootFolder).replaceCharacter('\\', '/');
    juce::StringArray segments;
    segments.addTokens(rel, "/", "");
    // Check parent directories only (filename already checked above)
    for (int i = 0; i + 1 < segments.size(); ++i)
    {
        const auto seg = segments[i];
        if (seg == ".." || seg == ".")
            continue;
        if (seg == "__MACOSX" || seg.startsWith("."))
            return true;
        if (hasLoopOrBpmSignal(seg.toStdString()))
            return true;
    }
    return false;
}

juce::String normalizeSampleDisplayName(const juce::String& rawStem)
{
    juce::String working = rawStem.replaceCharacter('_', ' ').trim();
    if (working.isEmpty())
        return rawStem.trim();

    // Split on " - " (spaced hyphen) while keeping hyphenated words intact
    std::vector<juce::String> segments;
    {
        int start = 0;
        for (;;)
        {
            const int pos = working.indexOf(start, " - ");
            if (pos < 0)
            {
                auto seg = working.substring(start).trim();
                if (seg.isNotEmpty())
                    segments.push_back(std::move(seg));
                break;
            }
            auto seg = working.substring(start, pos).trim();
            if (seg.isNotEmpty())
                segments.push_back(std::move(seg));
            start = pos + 3;
        }
    }

    // Drop leading vendor/pack/collab segments (e.g. "Studio - Pack Vol 1 - Kick 1 - D"
    // or "Alpha x Beta - Snare 02") while preserving core drum name, number, and key suffix.
    std::size_t keepStart = 0;
    if (segments.size() >= 2)
    {
        for (std::size_t i = 0; i + 1 < segments.size(); ++i)
        {
            const auto segTokens = tokenizeLower(segments[i].toStdString());
            bool hasCoreToken = false;
            for (const auto& t : segTokens)
            {
                if (isDrumCoreKeyword(t))
                {
                    hasCoreToken = true;
                    break;
                }
            }
            const bool looksLikePrefix = !hasCoreToken && !isNoteSuffixToken(segments[i]);
            if (looksLikePrefix && i == keepStart)
                keepStart = i + 1;
            else
                break;
        }
    }

    // Rejoin remaining segments, preserving trailing note suffix with " - "
    juce::String result;
    for (std::size_t i = keepStart; i < segments.size(); ++i)
    {
        if (result.isNotEmpty())
            result << " - ";
        result << segments[i];
    }

    // If the first remaining segment still has a pack title prepended before the drum keyword
    // (e.g. "PackName Vol 2 Kick 01"), check if it begins with non-drum words followed by a drum keyword.
    {
        juce::StringArray words;
        words.addTokens(result, " ", "");
        int firstDrumWord = -1;
        for (int i = 0; i < words.size(); ++i)
        {
            if (words[i] == "-")
                break;
            const auto tokList = tokenizeLower(words[i].toStdString());
            for (const auto& tok : tokList)
            {
                if (isDrumCoreKeyword(tok))
                {
                    firstDrumWord = i;
                    break;
                }
            }
            if (firstDrumWord >= 0)
                break;
        }

        // Only strip leading non-drum words when there are >= 2 words before the drum keyword
        // (avoids stripping single descriptive adjectives like "Punchy Kick 1" or "Dirty 808").
        if (firstDrumWord >= 3)
        {
            juce::String trimmed;
            for (int i = firstDrumWord; i < words.size(); ++i)
            {
                if (trimmed.isNotEmpty())
                    trimmed << ' ';
                trimmed << words[i];
            }
            if (trimmed.trim().isNotEmpty())
                result = trimmed.trim();
        }
    }

    // Collapse repeated spaces
    while (result.contains("  "))
        result = result.replace("  ", " ");
    result = result.trim();

    if (result.length() < 2)
        return rawStem.trim();
    return result;
}

juce::String extractNoteLabel(const juce::String& name)
{
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return {};

    // Check after last " - "
    const int dashIdx = trimmed.lastIndexOf(" - ");
    if (dashIdx >= 0)
    {
        const auto tail = trimmed.substring(dashIdx + 3).trim();
        if (isNoteSuffixToken(tail))
            return tail;
    }

    // Check last space/underscore token (only if preceded by another token)
    const auto normalized = trimmed.replaceCharacter('_', ' ');
    const int spIdx = normalized.lastIndexOfChar(' ');
    if (spIdx > 0)
    {
        const auto tail = normalized.substring(spIdx + 1).trim();
        // Avoid treating single letters like "A" as a note unless sharp/flat/minor or preceded by dash/808/sub
        if (isNoteSuffixToken(tail) && (tail.length() >= 2 || dashIdx >= 0))
            return tail;
    }

    return {};
}

int naturalCompareStrings(const juce::String& a, const juce::String& b) noexcept
{
    const auto sa = a.toRawUTF8();
    const auto sb = b.toRawUTF8();
    std::size_t ia = 0;
    std::size_t ib = 0;

    while (sa[ia] != '\0' && sb[ib] != '\0')
    {
        const char ca = sa[ia];
        const char cb = sb[ib];

        if (isDigitChar(ca) && isDigitChar(cb))
        {
            const std::size_t startA = ia;
            const std::size_t startB = ib;
            while (sa[ia] == '0') ++ia;
            while (sb[ib] == '0') ++ib;

            const std::size_t digStartA = ia;
            const std::size_t digStartB = ib;
            while (isDigitChar(sa[ia])) ++ia;
            while (isDigitChar(sb[ib])) ++ib;

            const std::size_t lenA = ia - digStartA;
            const std::size_t lenB = ib - digStartB;
            if (lenA != lenB)
                return lenA < lenB ? -1 : 1;

            for (std::size_t k = 0; k < lenA; ++k)
            {
                if (sa[digStartA + k] != sb[digStartB + k])
                    return sa[digStartA + k] < sb[digStartB + k] ? -1 : 1;
            }

            // Same numeric value: prefer fewer leading zeros
            const std::size_t totalA = ia - startA;
            const std::size_t totalB = ib - startB;
            if (totalA != totalB)
                return totalA < totalB ? -1 : 1;
            continue;
        }

        const unsigned char la = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(ca)));
        const unsigned char lb = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(cb)));
        if (la != lb)
            return la < lb ? -1 : 1;
        ++ia;
        ++ib;
    }

    if (sa[ia] == '\0' && sb[ib] == '\0')
        return 0;
    return sa[ia] == '\0' ? -1 : 1;
}

ImportResult importKitFolder(const juce::File& folder, int fallbackKitIndex)
{
    ImportResult result;
    result.patch = factoryPatch(fallbackKitIndex);

    if (!folder.exists() || !folder.isDirectory())
    {
        result.errorMessage = "Selected path is not an accessible directory.";
        return result;
    }

    std::error_code ec;
    const auto rootCanonical = std::filesystem::canonical(toFsPath(folder.getFullPathName()), ec);
    if (ec)
    {
        result.errorMessage = "Failed to resolve canonical kit directory path.";
        return result;
    }

    const juce::File rootFile(fromFsPath(rootCanonical));
    std::vector<juce::File> audioFiles;
    std::size_t visitedCount = 0;
    collectFilesRecursive(rootFile, rootCanonical, 0, visitedCount, result.skippedLoops, result.skippedMeta, audioFiles);

    // Mark all Bank A core pads as fallback defaults initially; matched ones clear this flag.
    for (int i = 0; i < padsPerBank; ++i)
        result.patch.pads[static_cast<std::size_t>(i)].isFallbackDefault = true;

    result.patch.kitName = rootFile.getFileName().isNotEmpty() ? rootFile.getFileName() : "Custom Kit";
    result.patch.sourceFolder = rootFile.getFullPathName();
    result.patch.isCustomPack = true;
    result.patch.unmappedItems.clear();

    std::map<PadCategory, std::vector<SampleVariant>> grouped;
    result.scannedAudio = static_cast<int>(audioFiles.size());

    for (const auto& file : audioFiles)
    {
        const auto rel = file.getRelativePathFrom(rootFile).replaceCharacter('\\', '/');
        juce::StringArray segs;
        segs.addTokens(rel, "/", "");
        std::vector<juce::String> parentFolders;
        for (int i = 0; i + 1 < segs.size(); ++i)
            parentFolders.push_back(segs[i]);

        const auto rawStem = file.getFileNameWithoutExtension();
        const auto displayName = normalizeSampleDisplayName(rawStem);
        const auto noteLabel = extractNoteLabel(displayName);
        const auto inference = inferCategory(displayName, rawStem, parentFolders);

        if (inference.confidence == MatchConfidence::ambiguous || inference.confidence == MatchConfidence::unrecognized)
        {
            ImportIssue issue;
            issue.sourcePath = file.getFullPathName();
            issue.displayName = displayName;
            issue.inferredCategory = inference.category;
            issue.reason = inference.reason;
            issue.assignedPadIndex = -1;
            issue.candidateCategories = inference.candidates;
            result.patch.unmappedItems.push_back(std::move(issue));
            continue;
        }

        SampleVariant v;
        v.displayName = displayName;
        v.sourcePath = file.getFullPathName();
        v.noteLabel = noteLabel;
        v.inferredCategory = inference.category;
        v.confidence = inference.confidence;
        grouped[inference.category].push_back(std::move(v));
    }

    // Natural numeric sort inside every category bucket
    for (auto& [cat, list] : grouped)
    {
        std::sort(list.begin(), list.end(), [](const SampleVariant& a, const SampleVariant& b) {
            return naturalCompareStrings(a.displayName, b.displayName) < 0;
        });
    }

    // Natural sort unmapped items too for clean mapper UX
    std::sort(result.patch.unmappedItems.begin(), result.patch.unmappedItems.end(),
              [](const ImportIssue& a, const ImportIssue& b) {
                  return naturalCompareStrings(a.displayName, b.displayName) < 0;
              });

    // Assign Bank A (0..15) and Bank B (16..31) slots
    assignCategoryToPads(result.patch, grouped[PadCategory::kick],      { 0, 13 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::snare],     { 1, 14 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::clap],      { 2, 20 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::sub808],    { 3, 19 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::closedHat], { 4, 15 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::openHat],   { 5, 21 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::perc],      { 6, 7, 22, 23 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::crash],     { 8, 24 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::ride],      { 9, 25 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::fx],        { 10, 11, 26, 27 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::rim],       { 12, 28 }, result.mappedVariants);
    assignCategoryToPads(result.patch, grouped[PadCategory::tom],       { 16, 17, 18 }, result.mappedVariants);

    result.issueCount = static_cast<int>(result.patch.unmappedItems.size());
    int missingCore = 0;
    for (int i = 0; i < padsPerBank; ++i)
    {
        if (result.patch.pads[static_cast<std::size_t>(i)].isFallbackDefault)
            ++missingCore;
    }
    result.missingCorePads = missingCore;

    result.patch = sanitize(std::move(result.patch));
    result.ok = true;
    return result;
}

bool reassignIssueToPad(Patch& patch, std::size_t issueIdx, int targetPadIndex)
{
    if (issueIdx >= patch.unmappedItems.size())
        return false;

    auto& issue = patch.unmappedItems[issueIdx];
    if (targetPadIndex < 0)
    {
        issue.assignedPadIndex = -1;
        return true;
    }
    if (targetPadIndex >= totalPads)
        return false;

    auto& pad = patch.pads[static_cast<std::size_t>(targetPadIndex)];
    // Avoid duplicating the same sourcePath if already present on the target pad
    int existingIdx = -1;
    for (std::size_t i = 0; i < pad.variants.size(); ++i)
    {
        if (pad.variants[i].sourcePath.isNotEmpty() && pad.variants[i].sourcePath == issue.sourcePath)
        {
            existingIdx = static_cast<int>(i);
            break;
        }
    }

    if (existingIdx >= 0)
    {
        pad.selectedVariantIndex = existingIdx;
    }
    else
    {
        SampleVariant v;
        v.displayName = issue.displayName;
        v.sourcePath = issue.sourcePath;
        v.noteLabel = extractNoteLabel(issue.displayName);
        v.inferredCategory = pad.category;
        v.confidence = MatchConfidence::high;
        pad.variants.push_back(std::move(v));
        pad.selectedVariantIndex = static_cast<int>(pad.variants.size()) - 1;
    }

    pad.isFallbackDefault = false;
    issue.assignedPadIndex = targetPadIndex;
    return true;
}
} // namespace musika::kinetik
