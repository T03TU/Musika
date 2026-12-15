// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ExternalTools.h"

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <vector>
#endif

namespace musika::storage
{

juce::StringArray ExternalTools::buildLaunchArguments(const ExternalToolSlot& slot, const juce::File& target)
{
    juce::StringArray args;
    if (slot.isEmpty())
        return args;

    args.add(slot.executable.getFullPathName());

    switch (slot.mode)
    {
        case ExternalLaunchMode::withPath:
            if (target != juce::File())
            {
                const auto dir = target.isDirectory() ? target : target.getParentDirectory();
                if (dir != juce::File())
                    args.add(dir.getFullPathName());
            }
            break;

        case ExternalLaunchMode::withFile:
            if (target != juce::File())
                args.add(target.getFullPathName());
            break;

        case ExternalLaunchMode::atStartup:
            break;
    }

    return args;
}

juce::String ExternalTools::quoteWindowsArgument(const juce::String& arg)
{
    if (arg.isNotEmpty() && !arg.containsAnyOf(" \t\n\v\""))
        return arg;

    juce::String out;
    out << '"';

    int numBackslashes = 0;
    for (int i = 0; i < arg.length(); ++i)
    {
        const auto ch = arg[i];
        if (ch == '\\')
        {
            ++numBackslashes;
        }
        else if (ch == '"')
        {
            for (int b = 0; b < numBackslashes * 2 + 1; ++b)
                out << '\\';
            out << '"';
            numBackslashes = 0;
        }
        else
        {
            for (int b = 0; b < numBackslashes; ++b)
                out << '\\';
            numBackslashes = 0;
            out << ch;
        }
    }

    // Escape trailing backslashes before the closing quote
    for (int b = 0; b < numBackslashes * 2; ++b)
        out << '\\';
    out << '"';
    return out;
}

juce::String ExternalTools::buildCommandLine(const juce::StringArray& args)
{
    juce::StringArray quoted;
    for (const auto& arg : args)
        quoted.add(quoteWindowsArgument(arg));
    return quoted.joinIntoString(" ");
}

bool ExternalTools::launch(const ExternalToolSlot& slot, const juce::File& target)
{
    if (slot.isEmpty() || !slot.executable.existsAsFile())
        return false;

    const auto args = buildLaunchArguments(slot, target);
    if (args.isEmpty())
        return false;

#if JUCE_WINDOWS
    const auto cmdLine = buildCommandLine(args);
    const auto wideCmd = cmdLine.toWideCharPointer();
    std::vector<wchar_t> mutableCmd(wideCmd, wideCmd + wcslen(wideCmd) + 1);

    STARTUPINFOW si {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi {};

    const auto exePath = slot.executable.getFullPathName();
    const BOOL ok = ::CreateProcessW(
        exePath.toWideCharPointer(),
        mutableCmd.data(),
        nullptr,
        nullptr,
        FALSE,
        DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP,
        nullptr,
        nullptr,
        &si,
        &pi);

    if (!ok)
        return false;

    ::CloseHandle(pi.hProcess);
    ::CloseHandle(pi.hThread);
    return true;
#else
    juce::ChildProcess process;
    return process.start(args, 0);
#endif
}

std::optional<ExternalToolSlot> ExternalTools::defaultAudioEditor(const FileSettings& settings)
{
    for (const auto& tool : settings.tools)
    {
        if (!tool.isEmpty() && tool.defaultAudioEditor)
            return tool;
    }
    return std::nullopt;
}

std::vector<ExternalToolSlot> ExternalTools::toolsForMode(const FileSettings& settings, ExternalLaunchMode mode)
{
    std::vector<ExternalToolSlot> result;
    for (const auto& tool : settings.tools)
    {
        if (!tool.isEmpty() && tool.mode == mode)
            result.push_back(tool);
    }
    return result;
}

} // namespace musika::storage
