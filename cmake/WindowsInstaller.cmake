# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 MusikaAudio

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_VS_PLATFORM_NAME STREQUAL "x64")
    message(FATAL_ERROR "The Musika installer requires a Visual Studio x64 build.")
endif()

find_program(MUSIKA_MAKENSIS NAMES makensis REQUIRED)
find_program(MUSIKA_POWERSHELL NAMES powershell pwsh REQUIRED)
set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
include(InstallRequiredSystemLibraries)
if(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    message(FATAL_ERROR "Visual C++ redistributable files are missing. Install the MSVC x64 build tools.")
endif()

option(MUSIKA_USE_SIGNPATH "Package SignPath-signed Musika.exe and Uninstall.exe into the installer" OFF)
option(MUSIKA_VERIFY_SIGNPATH "Verify SignPath Foundation Authenticode signatures on staged signed binaries" OFF)
set(MUSIKA_SIGNPATH_DIR "${PROJECT_SOURCE_DIR}/out/installer/signpath"
    CACHE PATH "Staging directory for SignPath unsigned and signed binaries")
set(MUSIKA_SIGNED_EXE "" CACHE FILEPATH "Optional path to a SignPath-signed Musika.exe binary")
set(MUSIKA_SIGNED_UNINSTALLER "" CACHE FILEPATH "Optional path to a SignPath-signed Uninstall.exe binary")
set(MUSIKA_SIGNED_SETUP "" CACHE FILEPATH "Optional path to a SignPath-signed Setup.exe binary for verification")
set(MUSIKA_SIGNPATH_SIGNER "SignPath Foundation"
    CACHE STRING "Expected certificate subject substring for SignPath verification")

foreach(path_var IN ITEMS MUSIKA_SIGNPATH_DIR MUSIKA_SIGNED_EXE MUSIKA_SIGNED_UNINSTALLER MUSIKA_SIGNED_SETUP)
    if(${path_var})
        cmake_path(ABSOLUTE_PATH ${path_var} BASE_DIRECTORY "${PROJECT_SOURCE_DIR}" NORMALIZE)
    endif()
endforeach()

set(root_notices
    "${PROJECT_SOURCE_DIR}/LICENSE|LICENSE.txt"
    "${PROJECT_SOURCE_DIR}/NOTICE.md|NOTICE.md"
)
set(juce_modules "${juce_SOURCE_DIR}/modules")
set(installer_notices
    "${juce_SOURCE_DIR}/LICENSE.md|JUCE.md"
    "${juce_modules}/juce_audio_processors/format_types/VST3_SDK/LICENSE.txt|VST3.txt"
    "${juce_modules}/juce_audio_formats/codecs/flac/Flac Licence.txt|FLAC.txt"
    "${juce_modules}/juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt|Ogg Vorbis.txt"
    "${juce_modules}/juce_graphics/image_formats/jpglib/README|JPEG.txt"
    "${juce_modules}/juce_graphics/image_formats/pnglib/LICENSE|libpng.txt"
    "${juce_modules}/juce_core/zip/zlib/README|zlib.txt"
    "${juce_modules}/juce_graphics/fonts/harfbuzz/COPYING|HarfBuzz.txt"
    "${juce_modules}/juce_graphics/unicode/sheenbidi/LICENSE|SheenBidi.txt"
)

set(payload_install [=[!macro InstallPayload
  SetOutPath "$INSTDIR"
]=])
set(payload_uninstall "!macro RemovePayload\n")
foreach(runtime IN LISTS CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    cmake_path(GET runtime FILENAME filename)
    cmake_path(NATIVE_PATH runtime native_source)
    string(APPEND payload_install "  File \"${native_source}\"\n")
    string(APPEND payload_uninstall "  Delete \"$INSTDIR\\${filename}\"\n")
endforeach()
foreach(notice IN LISTS root_notices)
    string(REPLACE "|" ";" notice "${notice}")
    list(GET notice 0 source)
    list(GET notice 1 filename)
    cmake_path(NATIVE_PATH source native_source)
    string(APPEND payload_install "  File \"/oname=${filename}\" \"${native_source}\"\n")
    string(APPEND payload_uninstall "  Delete \"$INSTDIR\\${filename}\"\n")
endforeach()

string(APPEND payload_install "  SetOutPath \"$INSTDIR\\Licenses\"\n")
foreach(notice IN LISTS installer_notices)
    string(REPLACE "|" ";" notice "${notice}")
    list(GET notice 0 source)
    list(GET notice 1 filename)
    cmake_path(NATIVE_PATH source native_source)
    string(APPEND payload_install "  File \"/oname=${filename}\" \"${native_source}\"\n")
    string(APPEND payload_uninstall "  Delete \"$INSTDIR\\Licenses\\${filename}\"\n")
endforeach()

set(installer_dir "${PROJECT_SOURCE_DIR}/out/installer")
set(installer_setup_exe "${installer_dir}/Musika-${PROJECT_VERSION}-Windows-x64-Setup.exe")
set(payload_script "${CMAKE_CURRENT_BINARY_DIR}/MusikaInstallerPayload.nsh")
file(GENERATE OUTPUT "${payload_script}" CONTENT
    "${payload_install}!macroend\n${payload_uninstall}  RMDir \"$INSTDIR\\Licenses\"\n!macroend\n")

get_target_property(musika_icon Musika JUCE_ICON_FILE)

set(signpath_unsigned_dir "${MUSIKA_SIGNPATH_DIR}/unsigned")
set(signpath_signed_dir "${MUSIKA_SIGNPATH_DIR}/signed")
set(unsigned_exe "${signpath_unsigned_dir}/Musika.exe")
set(unsigned_uninstaller "${signpath_unsigned_dir}/Uninstall.exe")
set(uninst_stub "${CMAKE_CURRENT_BINARY_DIR}/Musika-uninst-stub.exe")

# Stage Musika.exe and the standalone NSIS Uninstall.exe for SignPath signing.
add_custom_target(MusikaInstallerStageUnsigned
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${signpath_unsigned_dir}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Musika>" "${unsigned_exe}"
    COMMAND "${CMAKE_COMMAND}" -E rm -f "${unsigned_uninstaller}" "${uninst_stub}"
    COMMAND "${MUSIKA_MAKENSIS}" /V3
        "/DMUSIKA_CONFIG=$<CONFIG>"
        "/DMUSIKA_VERSION=${PROJECT_VERSION}"
        "/DMUSIKA_EXE=$<SHELL_PATH:$<TARGET_FILE:Musika>>"
        "/DMUSIKA_ICON=$<SHELL_PATH:${musika_icon}>"
        "/DMUSIKA_PAYLOAD=$<SHELL_PATH:${payload_script}>"
        "/DMUSIKA_SETUP=$<SHELL_PATH:${uninst_stub}>"
        "/DMUSIKA_EXPORT_UNINST=$<SHELL_PATH:${unsigned_uninstaller}>"
        "$<SHELL_PATH:${PROJECT_SOURCE_DIR}/packaging/Musika.nsi>"
    COMMAND "${CMAKE_COMMAND}" -E rm -f "${uninst_stub}"
    DEPENDS Musika
    VERBATIM
)

set(effective_signed_exe "${MUSIKA_SIGNED_EXE}")
set(effective_signed_uninstaller "${MUSIKA_SIGNED_UNINSTALLER}")
if(MUSIKA_USE_SIGNPATH)
    if(NOT effective_signed_exe)
        set(effective_signed_exe "${signpath_signed_dir}/Musika.exe")
    endif()
    if(NOT effective_signed_uninstaller)
        set(effective_signed_uninstaller "${signpath_signed_dir}/Uninstall.exe")
    endif()
endif()

set(verify_inputs)
if(effective_signed_exe)
    list(APPEND verify_inputs "${effective_signed_exe}")
    set(installer_exe_arg "/DMUSIKA_EXE=$<SHELL_PATH:${effective_signed_exe}>")
else()
    set(installer_exe_arg "/DMUSIKA_EXE=$<SHELL_PATH:$<TARGET_FILE:Musika>>")
endif()

set(installer_uninst_arg)
if(effective_signed_uninstaller)
    list(APPEND verify_inputs "${effective_signed_uninstaller}")
    set(installer_uninst_arg "/DMUSIKA_SIGNED_UNINST=$<SHELL_PATH:${effective_signed_uninstaller}>")
endif()

set(verify_input_commands)
foreach(input_path IN LISTS verify_inputs)
    set(verify_args
        -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_LIST_DIR}/VerifySignPath.ps1"
        -Path "${input_path}"
    )
    if(MUSIKA_VERIFY_SIGNPATH)
        list(APPEND verify_args -RequireSignature -ExpectedSigner "${MUSIKA_SIGNPATH_SIGNER}")
    endif()
    list(APPEND verify_input_commands COMMAND "${MUSIKA_POWERSHELL}" ${verify_args})
endforeach()

add_custom_target(MusikaInstaller
    ${verify_input_commands}
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${installer_dir}"
    COMMAND "${MUSIKA_MAKENSIS}" /V3
        "/DMUSIKA_CONFIG=$<CONFIG>"
        "/DMUSIKA_VERSION=${PROJECT_VERSION}"
        "${installer_exe_arg}"
        "/DMUSIKA_ICON=$<SHELL_PATH:${musika_icon}>"
        "/DMUSIKA_PAYLOAD=$<SHELL_PATH:${payload_script}>"
        "/DMUSIKA_SETUP=$<SHELL_PATH:${installer_setup_exe}>"
        ${installer_uninst_arg}
        "$<SHELL_PATH:${PROJECT_SOURCE_DIR}/packaging/Musika.nsi>"
    DEPENDS Musika
    VERBATIM
)

set(effective_signed_setup "${MUSIKA_SIGNED_SETUP}")
if(NOT effective_signed_setup)
    set(effective_signed_setup "${installer_setup_exe}")
endif()

set(verify_final_commands)
foreach(verify_path IN LISTS verify_inputs effective_signed_setup)
    list(APPEND verify_final_commands
        COMMAND "${MUSIKA_POWERSHELL}"
            -NoProfile -ExecutionPolicy Bypass
            -File "${CMAKE_CURRENT_LIST_DIR}/VerifySignPath.ps1"
            -Path "${verify_path}"
            -RequireSignature
            -ExpectedSigner "${MUSIKA_SIGNPATH_SIGNER}"
    )
endforeach()

add_custom_target(MusikaInstallerVerifySignPath
    ${verify_final_commands}
    VERBATIM
)
