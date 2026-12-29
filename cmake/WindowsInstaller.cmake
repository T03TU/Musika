# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 MusikaAudio

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_VS_PLATFORM_NAME STREQUAL "x64")
    message(FATAL_ERROR "The Musika installer requires a Visual Studio x64 build.")
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(MUSIKA_POWERSHELL NAMES powershell pwsh REQUIRED)
set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
include(InstallRequiredSystemLibraries)
if(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    message(FATAL_ERROR "Visual C++ redistributable files are missing. Install the MSVC x64 build tools.")
endif()

option(MUSIKA_USE_SIGNPATH "Package SignPath-signed Musika.exe and MusikaMaintenance.exe into the installer" OFF)
option(MUSIKA_VERIFY_SIGNPATH "Verify SignPath Foundation Authenticode signatures on staged signed binaries" OFF)
option(MUSIKA_BUNDLE_DEMOS "Generate and bundle factory demo .musika projects into the installer payload" ON)
set(MUSIKA_SIGNPATH_DIR "${PROJECT_SOURCE_DIR}/out/installer/signpath"
    CACHE PATH "Staging directory for SignPath unsigned and signed binaries")
set(MUSIKA_SIGNED_EXE "" CACHE FILEPATH "Optional path to a SignPath-signed Musika.exe binary")
set(MUSIKA_SIGNED_MAINTENANCE "" CACHE FILEPATH "Optional path to a SignPath-signed MusikaMaintenance.exe binary")
set(MUSIKA_SIGNED_UNINSTALLER "" CACHE FILEPATH "Deprecated alias for MUSIKA_SIGNED_MAINTENANCE")
set(MUSIKA_SIGNED_SETUP "" CACHE FILEPATH "Optional path to a SignPath-signed Setup.exe binary for verification")
set(MUSIKA_SIGNPATH_SIGNER "SignPath Foundation"
    CACHE STRING "Expected certificate subject substring for SignPath verification")

foreach(path_var IN ITEMS MUSIKA_SIGNPATH_DIR MUSIKA_SIGNED_EXE MUSIKA_SIGNED_MAINTENANCE MUSIKA_SIGNED_UNINSTALLER MUSIKA_SIGNED_SETUP)
    if(${path_var})
        cmake_path(ABSOLUTE_PATH ${path_var} BASE_DIRECTORY "${PROJECT_SOURCE_DIR}" NORMALIZE)
    endif()
endforeach()

set(pack_script "${PROJECT_SOURCE_DIR}/scripts/pack_installer.py")
set(verify_signpath_script "${CMAKE_CURRENT_LIST_DIR}/VerifySignPath.ps1")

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

set(extra_file_args)
foreach(runtime IN LISTS CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    cmake_path(GET runtime FILENAME filename)
    list(APPEND extra_file_args --extra-file "${runtime}=${filename}")
endforeach()
foreach(notice IN LISTS root_notices)
    string(REPLACE "|" ";" notice "${notice}")
    list(GET notice 0 source)
    list(GET notice 1 filename)
    list(APPEND extra_file_args --extra-file "${source}=${filename}")
endforeach()
foreach(notice IN LISTS installer_notices)
    string(REPLACE "|" ";" notice "${notice}")
    list(GET notice 0 source)
    list(GET notice 1 filename)
    list(APPEND extra_file_args --extra-file "${source}=Licenses/${filename}")
endforeach()

set(installer_dir "${PROJECT_SOURCE_DIR}/out/installer")
set(installer_prefix "Musika-${PROJECT_VERSION}-Windows-x64")
set(installer_setup_exe "${installer_dir}/${installer_prefix}-Setup.exe")
set(installer_payload_zip "${installer_dir}/${installer_prefix}-payload.zip")
set(installer_demos_dir "${CMAKE_CURRENT_BINARY_DIR}/installer_demos")

set(signpath_unsigned_dir "${MUSIKA_SIGNPATH_DIR}/unsigned")
set(signpath_signed_dir "${MUSIKA_SIGNPATH_DIR}/signed")
set(unsigned_exe "${signpath_unsigned_dir}/Musika.exe")
set(unsigned_maintenance "${signpath_unsigned_dir}/MusikaMaintenance.exe")

# Pass-1 staging: unsigned Musika.exe and payload-free MusikaMaintenance.exe (copy of MusikaSetup.exe).
add_custom_target(MusikaInstallerStageUnsigned
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${signpath_unsigned_dir}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Musika>" "${unsigned_exe}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:MusikaSetup>" "${unsigned_maintenance}"
    DEPENDS Musika MusikaSetup
    VERBATIM
)

set(effective_signed_exe "${MUSIKA_SIGNED_EXE}")
set(effective_signed_maintenance "${MUSIKA_SIGNED_MAINTENANCE}")
if(NOT effective_signed_maintenance AND MUSIKA_SIGNED_UNINSTALLER)
    set(effective_signed_maintenance "${MUSIKA_SIGNED_UNINSTALLER}")
endif()
if(MUSIKA_USE_SIGNPATH)
    if(NOT effective_signed_exe)
        set(effective_signed_exe "${signpath_signed_dir}/Musika.exe")
    endif()
    if(NOT effective_signed_maintenance)
        set(effective_signed_maintenance "${signpath_signed_dir}/MusikaMaintenance.exe")
    endif()
endif()

set(verify_inputs)
if(effective_signed_exe)
    list(APPEND verify_inputs "${effective_signed_exe}")
    set(pack_musika_exe "${effective_signed_exe}")
else()
    set(pack_musika_exe "$<TARGET_FILE:Musika>")
endif()

if(effective_signed_maintenance)
    list(APPEND verify_inputs "${effective_signed_maintenance}")
    set(pack_maintenance_exe "${effective_signed_maintenance}")
else()
    set(pack_maintenance_exe "$<TARGET_FILE:MusikaSetup>")
endif()

set(verify_input_commands)
foreach(input_path IN LISTS verify_inputs)
    set(verify_args
        -NoProfile -ExecutionPolicy Bypass
        -File "${verify_signpath_script}"
        -Path "${input_path}"
    )
    if(MUSIKA_VERIFY_SIGNPATH)
        list(APPEND verify_args -RequireSignature -ExpectedSigner "${MUSIKA_SIGNPATH_SIGNER}")
    endif()
    list(APPEND verify_input_commands COMMAND "${MUSIKA_POWERSHELL}" ${verify_args})
endforeach()

set(demo_commands)
set(demo_pack_args)
if(MUSIKA_BUNDLE_DEMOS)
    list(APPEND demo_commands
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${installer_demos_dir}"
        COMMAND "${Python3_EXECUTABLE}" "${pack_script}" --generate-demos "${installer_demos_dir}"
    )
    list(APPEND demo_pack_args --demos-dir "${installer_demos_dir}")
endif()

add_custom_target(MusikaInstaller
    ${verify_input_commands}
    ${demo_commands}
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${installer_dir}"
    COMMAND "${Python3_EXECUTABLE}" "${pack_script}"
        --pack
        --stub "$<TARGET_FILE:MusikaSetup>"
        --version "${PROJECT_VERSION}"
        --musika-exe "${pack_musika_exe}"
        --maintenance-exe "${pack_maintenance_exe}"
        ${extra_file_args}
        ${demo_pack_args}
        --output-dir "${installer_dir}"
    COMMAND "${Python3_EXECUTABLE}" "${pack_script}"
        --verify "${installer_setup_exe}"
        --expected-zip "${installer_payload_zip}"
    DEPENDS Musika MusikaSetup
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
            -File "${verify_signpath_script}"
            -Path "${verify_path}"
            -RequireSignature
            -ExpectedSigner "${MUSIKA_SIGNPATH_SIGNER}"
    )
endforeach()

# Post-Pass-2 check: confirm the MSKPAYL1 overlay & PE CheckSum survived Authenticode signing.
add_custom_target(MusikaInstallerVerifySignPath
    ${verify_final_commands}
    COMMAND "${Python3_EXECUTABLE}" "${pack_script}"
        --verify "${effective_signed_setup}"
        --expected-zip "${installer_payload_zip}"
    VERBATIM
)
