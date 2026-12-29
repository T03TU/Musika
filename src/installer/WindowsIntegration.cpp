// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "WindowsIntegration.h"
#include "PayloadArchive.h"
#include <cwchar>
#include <vector>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <objbase.h>
 #include <shellapi.h>
 #include <shlobj.h>
 #include <shlwapi.h>
 #include <tlhelp32.h>
#endif

namespace musika::installer::WindowsIntegration
{

namespace
{
#if JUCE_WINDOWS
bool regWriteString(HKEY root, const wchar_t* subKey, const wchar_t* valueName, const juce::String& data)
{
    HKEY key = nullptr;
    if (::RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    const auto* wide = data.toWideCharPointer();
    const DWORD byteSize = static_cast<DWORD>((std::wcslen(wide) + 1) * sizeof(wchar_t));
    const LONG rc = ::RegSetValueExW(key, valueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(wide), byteSize);
    ::RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

bool regWriteDword(HKEY root, const wchar_t* subKey, const wchar_t* valueName, DWORD data)
{
    HKEY key = nullptr;
    if (::RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    const LONG rc = ::RegSetValueExW(key, valueName, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&data), sizeof(data));
    ::RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

juce::String regReadString(HKEY root, const wchar_t* subKey, const wchar_t* valueName)
{
    HKEY key = nullptr;
    if (::RegOpenKeyExW(root, subKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return {};
    DWORD type = 0;
    DWORD byteSize = 0;
    if (::RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &byteSize) != ERROR_SUCCESS
        || (type != REG_SZ && type != REG_EXPAND_SZ) || byteSize == 0)
    {
        ::RegCloseKey(key);
        return {};
    }
    std::vector<wchar_t> buf(byteSize / sizeof(wchar_t) + 2, 0);
    const LONG rc = ::RegQueryValueExW(key, valueName, nullptr, &type, reinterpret_cast<BYTE*>(buf.data()), &byteSize);
    ::RegCloseKey(key);
    if (rc != ERROR_SUCCESS)
        return {};
    return juce::String(buf.data());
}

juce::String getEnvVar(const wchar_t* name)
{
    const DWORD needed = ::GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0)
        return {};
    std::vector<wchar_t> buf(needed + 1, 0);
    const DWORD written = ::GetEnvironmentVariableW(name, buf.data(), needed + 1);
    if (written == 0)
        return {};
    return juce::String(buf.data(), written);
}
#endif
} // namespace

juce::File defaultInstallDir()
{
#if JUCE_WINDOWS
    const auto localAppData = getEnvVar(L"LOCALAPPDATA");
    if (localAppData.isNotEmpty())
        return juce::File(localAppData).getChildFile("Programs").getChildFile(kAppName);
#endif
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Programs")
        .getChildFile(kAppName);
}

juce::File defaultUserDataDir()
{
    const auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    if (docs != juce::File())
        return docs.getChildFile(kAppName);
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(kAppName);
}

juce::File appDataSettingsDir()
{
#if JUCE_WINDOWS
    const auto appData = getEnvVar(L"APPDATA");
    if (appData.isNotEmpty())
        return juce::File(appData).getChildFile(kAppName);
#endif
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(kAppName);
}

juce::File startMenuShortcutPath()
{
#if JUCE_WINDOWS
    const auto appData = getEnvVar(L"APPDATA");
    if (appData.isNotEmpty())
        return juce::File(appData)
            .getChildFile("Microsoft")
            .getChildFile("Windows")
            .getChildFile("Start Menu")
            .getChildFile("Programs")
            .getChildFile("Musika.lnk");
#endif
    return {};
}

juce::File maintenanceShortcutPath()
{
#if JUCE_WINDOWS
    const auto appData = getEnvVar(L"APPDATA");
    if (appData.isNotEmpty())
        return juce::File(appData)
            .getChildFile("Microsoft")
            .getChildFile("Windows")
            .getChildFile("Start Menu")
            .getChildFile("Programs")
            .getChildFile("Musika Maintenance.lnk");
#endif
    return {};
}

juce::File desktopShortcutPath()
{
    const auto desktop = juce::File::getSpecialLocation(juce::File::userDesktopDirectory);
    if (desktop != juce::File())
        return desktop.getChildFile("Musika.lnk");
    return {};
}

InstalledState detectInstalledState()
{
    InstalledState state;
    state.userDataDir = defaultUserDataDir();

#if JUCE_WINDOWS
    const juce::String key(kUninstallRegKey);
    const auto installLoc = regReadString(HKEY_CURRENT_USER, key.toWideCharPointer(), L"InstallLocation").unquoted().trim();
    const auto displayVer = regReadString(HKEY_CURRENT_USER, key.toWideCharPointer(), L"DisplayVersion").trim();
    const auto userDataLoc = regReadString(HKEY_CURRENT_USER, key.toWideCharPointer(), L"UserDataLocation").unquoted().trim();
    const auto uninstallStr = regReadString(HKEY_CURRENT_USER, key.toWideCharPointer(), L"UninstallString").trim();

    if (installLoc.isNotEmpty())
        state.installDir = juce::File(installLoc);
    if (userDataLoc.isNotEmpty())
        state.userDataDir = juce::File(userDataLoc);

    if (displayVer.isNotEmpty())
        state.version = displayVer;

    if (uninstallStr.containsIgnoreCase(kLegacyUninstallExeName))
        state.isLegacyNsis = true;
#endif

    if (state.installDir == juce::File())
    {
        const auto defDir = defaultInstallDir();
        if (defDir.getChildFile(kMusikaExeName).existsAsFile())
            state.installDir = defDir;
    }

    if (state.installDir != juce::File())
    {
        state.exeExists = state.installDir.getChildFile(kMusikaExeName).existsAsFile();
        state.maintenanceExeExists = state.installDir.getChildFile(kMaintenanceExeName).existsAsFile();
        state.hasManifest = state.installDir.getChildFile(kManifestFileName).existsAsFile();

        if (!state.isLegacyNsis && state.installDir.getChildFile(kLegacyUninstallExeName).existsAsFile() && !state.maintenanceExeExists)
            state.isLegacyNsis = true;

        if (state.exeExists || state.version.isNotEmpty())
        {
            state.installed = state.exeExists || state.hasManifest || state.maintenanceExeExists;
            if (state.installDir.isDirectory())
                state.estimatedBytes = directorySizeBytes(state.installDir);
        }
    }

    return state;
}

std::int64_t availableDiskBytes(const juce::File& path)
{
#if JUCE_WINDOWS
    juce::File probe = path;
    while (probe != juce::File() && !probe.exists())
    {
        const auto parent = probe.getParentDirectory();
        if (parent == probe)
            break;
        probe = parent;
    }
    if (probe == juce::File())
        probe = defaultInstallDir().getParentDirectory();

    ULARGE_INTEGER freeBytesAvailable {};
    if (::GetDiskFreeSpaceExW(probe.getFullPathName().toWideCharPointer(), &freeBytesAvailable, nullptr, nullptr))
        return static_cast<std::int64_t>(freeBytesAvailable.QuadPart);
    return -1;
#else
    return static_cast<std::int64_t>(path.getBytesFreeOnVolume());
#endif
}

bool isCloudSyncedPath(const juce::File& path)
{
    if (path == juce::File())
        return false;

    const auto full = path.getFullPathName();
    const auto normalised = full.replaceCharacter('\\', '/');
    const auto segments = juce::StringArray::fromTokens(normalised, "/", "");
    for (const auto& seg : segments)
    {
        const auto lower = seg.trim().toLowerCase();
        if (lower == "onedrive" || lower.startsWith("onedrive - "))
            return true;
    }

#if JUCE_WINDOWS
    for (const auto* envName : { L"OneDrive", L"OneDriveConsumer", L"OneDriveCommercial" })
    {
        const auto envVal = getEnvVar(envName);
        if (envVal.isNotEmpty() && isPathWithinDirectory(path, juce::File(envVal)))
            return true;
    }

    const DWORD attrs = ::GetFileAttributesW(full.toWideCharPointer());
    if (attrs != INVALID_FILE_ATTRIBUTES)
    {
        constexpr DWORD kRecallDataAccess = 0x00400000u; // FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
        constexpr DWORD kRecallOnOpen     = 0x00040000u; // FILE_ATTRIBUTE_RECALL_ON_OPEN
        if ((attrs & (kRecallDataAccess | kRecallOnOpen)) != 0)
            return true;
    }
#endif

    return false;
}

bool hasWritePermission(const juce::File& directory)
{
    juce::File probeDir = directory;
    while (probeDir != juce::File() && !probeDir.isDirectory())
    {
        const auto parent = probeDir.getParentDirectory();
        if (parent == probeDir)
            break;
        probeDir = parent;
    }
    if (!probeDir.isDirectory())
        return false;

    const auto tempFile = probeDir.getChildFile(".musika-write-test-" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()));
    const bool ok = tempFile.replaceWithText("ok", false, false, "\n");
    if (tempFile.existsAsFile())
        tempFile.deleteFile();
    return ok;
}

std::int64_t directorySizeBytes(const juce::File& directory)
{
    if (!directory.isDirectory())
        return 0;

    std::int64_t total = 0;
    for (const auto& entry : juce::RangedDirectoryIterator(directory, true, "*", juce::File::findFiles))
        total += juce::jmax<std::int64_t>(0, entry.getFile().getSize());
    return total;
}

bool isMusikaRunning(std::vector<unsigned long>* pids)
{
    if (pids != nullptr)
        pids->clear();

#if JUCE_WINDOWS
    HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;

    PROCESSENTRY32W entry {};
    entry.dwSize = sizeof(entry);
    bool found = false;

    if (::Process32FirstW(snap, &entry))
    {
        const DWORD selfPid = ::GetCurrentProcessId();
        do
        {
            if (entry.th32ProcessID == selfPid)
                continue;
            if (::_wcsicmp(entry.szExeFile, L"Musika.exe") == 0)
            {
                found = true;
                if (pids != nullptr)
                    pids->push_back(entry.th32ProcessID);
            }
        } while (::Process32NextW(snap, &entry));
    }

    ::CloseHandle(snap);
    return found;
#else
    return false;
#endif
}

bool isFileLocked(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

#if JUCE_WINDOWS
    HANDLE h = ::CreateFileW(file.getFullPathName().toWideCharPointer(),
                             GENERIC_READ | GENERIC_WRITE,
                             0, // exclusive
                             nullptr,
                             OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL,
                             nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
        const DWORD err = ::GetLastError();
        return err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION;
    }
    ::CloseHandle(h);
    return false;
#else
    return false;
#endif
}

Result writeUninstallRegistry(const juce::File& installDir,
                              const juce::File& userDataDir,
                              const juce::String& version,
                              std::int64_t estimatedBytes)
{
#if JUCE_WINDOWS
    const juce::String keyStr(kUninstallRegKey);
    const auto* key = keyStr.toWideCharPointer();
    const auto musikaExe = installDir.getChildFile(kMusikaExeName).getFullPathName();
    const auto maintExe  = installDir.getChildFile(kMaintenanceExeName).getFullPathName();
    const auto quotedMaint = maintExe.quoted();

    const std::int64_t bytes = estimatedBytes > 0 ? estimatedBytes : directorySizeBytes(installDir);
    const DWORD sizeKb = static_cast<DWORD>(juce::jmax<std::int64_t>(0, (bytes + 1023) / 1024));

    bool ok = true;
    ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"DisplayName", kAppName);
    ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"DisplayVersion", version);
    ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"Publisher", kPublisher);
    ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"URLInfoAbout", kGitHubUrl);
    ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"DisplayIcon", musikaExe + ",0");
    ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"InstallLocation", installDir.getFullPathName());
    if (userDataDir != juce::File())
        ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"UserDataLocation", userDataDir.getFullPathName());
    ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"UninstallString", quotedMaint + " --mode=uninstall");
    ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"QuietUninstallString", quotedMaint + " --mode=uninstall --silent");
    ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"ModifyPath", quotedMaint + " --mode=hub");
    ok = ok && regWriteString(HKEY_CURRENT_USER, key, L"RepairPath", quotedMaint + " --mode=repair");
    ok = ok && regWriteDword(HKEY_CURRENT_USER, key, L"EstimatedSize", sizeKb);
    ok = ok && regWriteDword(HKEY_CURRENT_USER, key, L"NoModify", 0u);
    ok = ok && regWriteDword(HKEY_CURRENT_USER, key, L"NoRepair", 0u);

    return ok ? Result::success() : Result::fail("Failed to write uninstall registry entries.");
#else
    juce::ignoreUnused(installDir, userDataDir, version, estimatedBytes);
    return Result::success();
#endif
}

Result removeUninstallRegistry()
{
#if JUCE_WINDOWS
    const juce::String keyStr(kUninstallRegKey);
    const LSTATUS rc = ::RegDeleteTreeW(HKEY_CURRENT_USER, keyStr.toWideCharPointer());
    if (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND)
        return Result::success();
    return Result::fail("Failed to delete uninstall registry key (code " + juce::String(static_cast<int>(rc)) + ").");
#else
    return Result::success();
#endif
}

Result registerFileAssociation(const juce::File& musikaExe)
{
#if JUCE_WINDOWS
    using juce::WindowsRegistry;
    const juce::String root = "HKEY_CURRENT_USER\\Software\\Classes\\";
    const juce::String type(kProgId);
    const auto project = root + type;
    const auto extension = root + kProjectExtension;
    const auto executable = musikaExe.getFullPathName().quoted();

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
        ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return success ? Result::success() : Result::fail("Failed to register .musika file association.");
#else
    juce::ignoreUnused(musikaExe);
    return Result::success();
#endif
}

Result unregisterFileAssociation(const juce::File& musikaExe)
{
#if JUCE_WINDOWS
    juce::ignoreUnused(musikaExe);
    bool changed = false;

    const juce::String progKey = juce::String("Software\\Classes\\") + kProgId;
    if (::RegDeleteTreeW(HKEY_CURRENT_USER, progKey.toWideCharPointer()) == ERROR_SUCCESS)
        changed = true;

    const juce::String openWithKey = juce::String("Software\\Classes\\") + kProjectExtension + "\\OpenWithProgids";
    HKEY key = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, openWithKey.toWideCharPointer(), 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS)
    {
        if (::RegDeleteValueW(key, juce::String(kProgId).toWideCharPointer()) == ERROR_SUCCESS)
            changed = true;
        ::RegCloseKey(key);
    }

    const juce::String extKey = juce::String("Software\\Classes\\") + kProjectExtension;
    const auto currentDefault = regReadString(HKEY_CURRENT_USER, extKey.toWideCharPointer(), nullptr);
    if (currentDefault.equalsIgnoreCase(kProgId))
    {
        if (::RegOpenKeyExW(HKEY_CURRENT_USER, extKey.toWideCharPointer(), 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS)
        {
            if (::RegDeleteValueW(key, nullptr) == ERROR_SUCCESS)
                changed = true;
            ::RegCloseKey(key);
        }
    }

    if (changed)
        ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return Result::success();
#else
    juce::ignoreUnused(musikaExe);
    return Result::success();
#endif
}

Result createShortcut(const juce::File& linkPath,
                      const juce::File& targetPath,
                      const juce::String& args,
                      const juce::String& description,
                      const juce::File& iconPath)
{
#if JUCE_WINDOWS
    if (linkPath == juce::File() || targetPath == juce::File())
        return Result::fail("Shortcut link or target path is empty.");

    linkPath.getParentDirectory().createDirectory();

    const HRESULT coHr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool shouldUninit = SUCCEEDED(coHr);
    if (FAILED(coHr) && coHr != RPC_E_CHANGED_MODE)
        return Result::fail("COM initialization failed for shortcut creation.");

    IShellLinkW* shellLink = nullptr;
    HRESULT hr = ::CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&shellLink));
    if (SUCCEEDED(hr) && shellLink != nullptr)
    {
        shellLink->SetPath(targetPath.getFullPathName().toWideCharPointer());
        shellLink->SetWorkingDirectory(targetPath.getParentDirectory().getFullPathName().toWideCharPointer());
        if (args.isNotEmpty())
            shellLink->SetArguments(args.toWideCharPointer());
        if (description.isNotEmpty())
            shellLink->SetDescription(description.toWideCharPointer());
        const auto effectiveIcon = (iconPath != juce::File()) ? iconPath : targetPath;
        shellLink->SetIconLocation(effectiveIcon.getFullPathName().toWideCharPointer(), 0);

        IPersistFile* persist = nullptr;
        hr = shellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&persist));
        if (SUCCEEDED(hr) && persist != nullptr)
        {
            hr = persist->Save(linkPath.getFullPathName().toWideCharPointer(), TRUE);
            persist->Release();
        }
        shellLink->Release();
    }

    if (shouldUninit)
        ::CoUninitialize();

    return SUCCEEDED(hr) ? Result::success()
                         : Result::fail("Failed to save shortcut: " + linkPath.getFullPathName());
#else
    juce::ignoreUnused(linkPath, targetPath, args, description, iconPath);
    return Result::success();
#endif
}

Result removeShortcut(const juce::File& linkPath)
{
    if (linkPath == juce::File() || !linkPath.existsAsFile())
        return Result::success();
    if (linkPath.deleteFile())
        return Result::success();
    return Result::fail("Could not delete shortcut: " + linkPath.getFullPathName());
}

bool launchExecutable(const juce::File& exe, const juce::String& args)
{
#if JUCE_WINDOWS
    if (!exe.existsAsFile())
        return false;
    juce::String cmdLine = exe.getFullPathName().quoted();
    if (args.isNotEmpty())
        cmdLine << ' ' << args;

    STARTUPINFOW si {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi {};
    const auto* wideCmd = cmdLine.toWideCharPointer();
    std::vector<wchar_t> mutableCmd(wideCmd, wideCmd + std::wcslen(wideCmd) + 1);

    const auto workDir = exe.getParentDirectory().getFullPathName();
    const BOOL ok = ::CreateProcessW(exe.getFullPathName().toWideCharPointer(),
                                     mutableCmd.data(),
                                     nullptr,
                                     nullptr,
                                     FALSE,
                                     0,
                                     nullptr,
                                     workDir.toWideCharPointer(),
                                     &si,
                                     &pi);
    if (ok)
    {
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);
        return true;
    }
    return false;
#else
    juce::ignoreUnused(exe, args);
    return false;
#endif
}

bool spawnSelfCopyForMaintenance(const CliOptions& opts)
{
#if JUCE_WINDOWS
    const auto selfExe = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    if (!selfExe.existsAsFile())
        return false;

    // Only relocate when running from inside the target install dir in update/uninstall mode.
    const auto targetDir = (opts.targetDir != juce::File()) ? opts.targetDir
                         : (opts.installDir != juce::File()) ? opts.installDir
                         : selfExe.getParentDirectory();

    if (opts.deleteSelf || !isPathWithinDirectory(selfExe, targetDir))
        return false;

    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto tempCopy = tempDir.getChildFile("MusikaMaintenance-" + juce::String(static_cast<unsigned int>(::GetCurrentProcessId())) + ".exe");
    if (!selfExe.copyFileTo(tempCopy))
        return false;

    CliOptions childOpts = opts;
    childOpts.targetDir = targetDir;
    childOpts.deleteSelf = true;
    return launchExecutable(tempCopy, childOpts.toCommandLineArgs());
#else
    juce::ignoreUnused(opts);
    return false;
#endif
}

void scheduleDeleteSelfOnExit(const juce::File& tempExe)
{
#if JUCE_WINDOWS
    if (!tempExe.existsAsFile())
        return;

    const auto rawPath = tempExe.getFullPathName();
    if (rawPath.containsChar('"'))
        return;

    wchar_t sysDir[MAX_PATH] {};
    const UINT sysLen = ::GetSystemDirectoryW(sysDir, MAX_PATH);
    if (sysLen == 0 || sysLen >= MAX_PATH)
        return;

    const auto cmdExe = juce::File(juce::String(sysDir, sysLen)).getChildFile("cmd.exe");
    if (!cmdExe.existsAsFile())
        return;

    // Escape '%' for cmd.exe parsing and pass explicit lpApplicationName (prevents CWE-426).
    const auto escapedPath = rawPath.replace("%", "%%");
    const juce::String cmd = cmdExe.getFullPathName().quoted()
                           + " /d /c ping 127.0.0.1 -n 3 > nul & del /f /q " + escapedPath.quoted();
    STARTUPINFOW si {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi {};
    const auto* wideCmd = cmd.toWideCharPointer();
    std::vector<wchar_t> mutableCmd(wideCmd, wideCmd + std::wcslen(wideCmd) + 1);

    if (::CreateProcessW(cmdExe.getFullPathName().toWideCharPointer(),
                         mutableCmd.data(), nullptr, nullptr, FALSE,
                         CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, nullptr, &si, &pi))
    {
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);
    }
#else
    juce::ignoreUnused(tempExe);
#endif
}

bool openUrlInBrowser(const juce::String& url)
{
    if (!url.startsWithIgnoreCase("https://") && !url.startsWithIgnoreCase("http://"))
        return false;
    return juce::URL(url).launchInDefaultBrowser();
}

bool openFileInShell(const juce::File& path)
{
    if (!path.exists())
        return false;
    return path.startAsProcess();
}

Result clearBrowserAndPluginCaches(juce::StringArray* removedFilesOut)
{
    if (removedFilesOut != nullptr)
        removedFilesOut->clear();

    const auto dir = appDataSettingsDir();
    if (!dir.isDirectory())
        return Result::success();

    // STRICTLY only remove cache/catalog files — NEVER workspace.xml or config.json.
    for (const auto* name : { "browser_state.json", "plugins.xml" })
    {
        const auto file = dir.getChildFile(name);
        if (file.existsAsFile())
        {
            if (file.deleteFile())
            {
                if (removedFilesOut != nullptr)
                    removedFilesOut->add(name);
            }
            else
            {
                return Result::fail("Could not clear cache file: " + file.getFullPathName());
            }
        }
    }
    return Result::success();
}

Result provisionUserDataFolders(const juce::File& userDataDir)
{
    if (userDataDir == juce::File())
        return Result::fail("User data folder path is empty.");

    const auto res = userDataDir.createDirectory();
    if (res.failed() && !userDataDir.isDirectory())
        return Result::fail("Could not create user data folder: " + userDataDir.getFullPathName());

    const std::initializer_list<const char*> subpaths[] = {
        { "Audio", "Recorded" },
        { "Audio", "Rendered" },
        { "Projects", "Backup" },
        { "Projects", "Templates" },
        { "Presets" }
    };

    for (const auto& parts : subpaths)
    {
        juce::File dir = userDataDir;
        for (const auto* part : parts)
            dir = dir.getChildFile(part);
        const auto subRes = dir.createDirectory();
        if (subRes.failed() && !dir.isDirectory())
            return Result::fail("Could not create directory: " + dir.getFullPathName());
    }

    return Result::success();
}

} // namespace musika::installer::WindowsIntegration
