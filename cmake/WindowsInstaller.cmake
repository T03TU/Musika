if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_VS_PLATFORM_NAME STREQUAL "x64")
    message(FATAL_ERROR "The Musika installer requires a Visual Studio x64 build.")
endif()

find_program(MUSIKA_MAKENSIS NAMES makensis REQUIRED)
set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
include(InstallRequiredSystemLibraries)
if(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
    message(FATAL_ERROR "Visual C++ redistributable files are missing. Install the MSVC x64 build tools.")
endif()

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
set(payload_script "${CMAKE_CURRENT_BINARY_DIR}/MusikaInstallerPayload.nsh")
file(GENERATE OUTPUT "${payload_script}" CONTENT
    "${payload_install}!macroend\n${payload_uninstall}  RMDir \"$INSTDIR\\Licenses\"\n!macroend\n")

get_target_property(musika_icon Musika JUCE_ICON_FILE)
add_custom_target(MusikaInstaller
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${installer_dir}"
    COMMAND "${MUSIKA_MAKENSIS}" /V3
        "/DMUSIKA_CONFIG=$<CONFIG>"
        "/DMUSIKA_VERSION=${PROJECT_VERSION}"
        "/DMUSIKA_EXE=$<SHELL_PATH:$<TARGET_FILE:Musika>>"
        "/DMUSIKA_ICON=$<SHELL_PATH:${musika_icon}>"
        "/DMUSIKA_PAYLOAD=$<SHELL_PATH:${payload_script}>"
        "/DMUSIKA_SETUP=$<SHELL_PATH:${installer_dir}/Musika-${PROJECT_VERSION}-Windows-x64-Setup.exe>"
        "$<SHELL_PATH:${PROJECT_SOURCE_DIR}/packaging/Musika.nsi>"
    DEPENDS Musika
    VERBATIM
)
