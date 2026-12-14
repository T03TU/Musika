// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ProjectFileAssociation.h"
#include <juce_core/juce_core.h>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shlobj.h>
#endif

namespace musika
{
bool registerProjectFileAssociation()
{
#if JUCE_WINDOWS
    using juce::WindowsRegistry;
    const juce::String root = "HKEY_CURRENT_USER\\Software\\Classes\\";
    const juce::String type = "Musika.Project";
    const auto project = root + type;
    const auto extension = root + ".musika";
    const auto executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                                      .getFullPathName().quoted();

    bool changed = false;
    const auto write = [&](const juce::String& path, const juce::String& value)
    {
        if (WindowsRegistry::getValue(path, "Musika registry value absent") == value)
            return true;
        if (!WindowsRegistry::setValue(path, value))
            return false;
        changed = true;
        return true;
    };

    const bool registered = write(project + "\\", "Musika Project")
        && write(project + "\\DefaultIcon\\", executable + ",0")
        && write(project + "\\shell\\open\\command\\", executable + " \"%1\"")
        && write(extension + "\\OpenWithProgids\\" + type, {});

    const auto current = WindowsRegistry::getValue("HKEY_CLASSES_ROOT\\.musika\\");
    const bool success = registered && (current.isNotEmpty() || write(extension + "\\", type));
    if (changed)
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return success;
#else
    return true;
#endif
}
}
