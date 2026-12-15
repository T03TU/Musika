// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "UserDataLayout.h"

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

namespace musika::storage
{

juce::File UserDataLayout::defaultRoot()
{
    const auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    if (docs != juce::File())
        return docs.getChildFile("Musika");
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Musika");
}

juce::Result UserDataLayout::provision(const juce::File& root)
{
    if (root == juce::File())
        return juce::Result::fail("User data folder path is empty.");

    const auto rootResult = root.createDirectory();
    if (rootResult.failed() && !root.isDirectory())
        return juce::Result::fail("Could not create user data folder: " + root.getFullPathName());

    const std::initializer_list<const char*> subpaths[] = {
        { "Audio", "Recorded" },
        { "Audio", "Rendered" },
        { "Projects", "Backup" },
        { "Projects", "Templates" },
        { "Presets" }
    };

    for (const auto& parts : subpaths)
    {
        juce::File dir = root;
        for (const auto* part : parts)
            dir = dir.getChildFile(part);
        const auto res = dir.createDirectory();
        if (res.failed() && !dir.isDirectory())
            return juce::Result::fail("Could not create directory: " + dir.getFullPathName());
    }

    return juce::Result::ok();
}

bool UserDataLayout::isCloudSyncedPath(const juce::String& path)
{
    const auto normalised = path.replaceCharacter('\\', '/');
    const auto segments = juce::StringArray::fromTokens(normalised, "/", "");
    for (const auto& seg : segments)
    {
        const auto lower = seg.trim().toLowerCase();
        if (lower == "onedrive" || lower.startsWith("onedrive - "))
            return true;
    }
    return false;
}

bool UserDataLayout::isCloudSynced(const juce::File& file)
{
    if (file == juce::File())
        return false;

    if (isCloudSyncedPath(file.getFullPathName()))
        return true;

#if JUCE_WINDOWS
    const auto attrs = ::GetFileAttributesW(file.getFullPathName().toWideCharPointer());
    if (attrs != INVALID_FILE_ATTRIBUTES)
    {
        constexpr DWORD recallDataAccess = 0x00400000u; // FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
        constexpr DWORD recallOnOpen     = 0x00040000u; // FILE_ATTRIBUTE_RECALL_ON_OPEN
        if ((attrs & (recallDataAccess | recallOnOpen)) != 0)
            return true;
    }
#endif

    return false;
}

} // namespace musika::storage
