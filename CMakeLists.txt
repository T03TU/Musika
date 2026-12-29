cmake_minimum_required(VERSION 3.22)

project(Musika VERSION 0.9.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

# Fetch JUCE
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(JUCE)

# Fetch Catch2 for unit tests
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.7.1
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(Catch2)

# Core Engine Library (shared between App and Tests)
add_library(MusikaCore STATIC
    src/hexion/Patch.cpp
    src/hexion/Engine.cpp
    src/hexion/Effects.cpp
    src/octaform/Catalog.h
    src/octaform/Catalog.cpp
    src/octaform/Patch.h
    src/octaform/Patch.cpp
    src/octaform/Effects.h
    src/octaform/Effects.cpp
    src/octaform/Engine.h
    src/octaform/Engine.cpp
    src/kinetik/Patch.h
    src/kinetik/Patch.cpp
    src/kinetik/KitImporter.h
    src/kinetik/KitImporter.cpp
    src/kinetik/SampleBank.h
    src/kinetik/SampleBank.cpp
    src/kinetik/Engine.h
    src/kinetik/Engine.cpp
    src/engine/TransportController.cpp
    src/engine/TransportController.h
    src/engine/Metronome.cpp
    src/engine/Metronome.h
    src/engine/TempoTapper.cpp
    src/engine/TempoTapper.h
    src/engine/AudioEngine.cpp
    src/engine/AudioEngine.h
    src/engine/AudioRecorder.cpp
    src/engine/AudioRecorder.h
    src/engine/LiveMidi.cpp
    src/engine/LiveMidi.h
    src/engine/MidiScale.h
    src/engine/MidiMapping.h
    src/engine/AutomationClip.cpp
    src/engine/AutomationClip.h
    src/engine/Project.h
    src/engine/SamplerSettings.h
    src/engine/SamplerStretch.cpp
    src/engine/SamplerStretch.h
    src/engine/SamplerCache.cpp
    src/engine/SamplerCache.h
    src/engine/EffectParameters.cpp
    src/engine/EffectParameters.h
    src/engine/ProjectHistory.h
    src/engine/StreamSource.cpp
    src/engine/StreamSource.h
    src/engine/Sequencer.cpp
    src/engine/Sequencer.h
    src/engine/Pattern.cpp
    src/engine/Pattern.h
    src/storage/DirectoryManager.cpp
    src/storage/DirectoryManager.h
    src/storage/FileSettings.cpp
    src/storage/FileSettings.h
    src/storage/BackupScheduler.cpp
    src/storage/BackupScheduler.h
    src/storage/BackupStore.cpp
    src/storage/BackupStore.h
    src/storage/UserDataLayout.cpp
    src/storage/UserDataLayout.h
    src/storage/ExternalTools.cpp
    src/storage/ExternalTools.h
    src/storage/NfoSidecar.cpp
    src/storage/NfoSidecar.h
    src/storage/ProjectSerializer.cpp
    src/storage/ProjectSerializer.h
    src/storage/MidiImporter.cpp
    src/storage/MidiImporter.h
    src/storage/WavExport.cpp
    src/storage/WavExport.h
    src/plugins/HostedProcessor.cpp
    src/plugins/HostedProcessor.h
    src/plugins/EffectDSP.cpp
    src/plugins/EffectDSP.h
    src/plugins/PluginManager.cpp
    src/plugins/PluginManager.h
    src/plugins/PluginWindow.cpp
    src/plugins/PluginWindow.h
)

target_include_directories(MusikaCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(MusikaCore PUBLIC
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_core
    juce::juce_data_structures
    juce::juce_dsp
    juce::juce_events
    juce::juce_graphics
    juce::juce_gui_basics
)

target_link_libraries(MusikaCore PRIVATE juce::juce_recommended_config_flags)

target_compile_definitions(MusikaCore PUBLIC
    JUCE_PLUGINHOST_VST3=1
    JUCE_WASAPI=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
)

option(MUSIKA_ENABLE_ASIO "Enable Steinberg ASIO support on Windows (requires ASIO SDK path)" OFF)
set(MUSIKA_ASIO_SDK_DIR "" CACHE PATH "Path to Steinberg ASIO SDK common directory")
if(WIN32 AND MUSIKA_ENABLE_ASIO)
    if(NOT EXISTS "${MUSIKA_ASIO_SDK_DIR}/iasiodrv.h")
        message(FATAL_ERROR "MUSIKA_ENABLE_ASIO=ON requires MUSIKA_ASIO_SDK_DIR pointing to ASIO SDK common/")
    endif()
    target_compile_definitions(MusikaCore PUBLIC JUCE_ASIO=1)
    target_include_directories(MusikaCore PUBLIC "${MUSIKA_ASIO_SDK_DIR}")
endif()

# Main GUI Application
juce_add_binary_data(MusikaBranding HEADER_NAME MusikaBranding.h NAMESPACE MusikaBranding
    SOURCES assets/musika.png)

juce_add_gui_app(Musika
    PRODUCT_NAME "Musika"
    COMPANY_NAME "MusikaAudio"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/musika.png"
    VERSION "${PROJECT_VERSION}"
)

target_compile_definitions(Musika PRIVATE MUSIKA_VERSION="${PROJECT_VERSION}")

if(TARGET Musika_rc_lib)
    # Refresh Windows version metadata when JUCE's generated app info changes.
    get_target_property(musika_generated_dir Musika JUCE_GENERATED_SOURCES_DIRECTORY)
    get_target_property(musika_info_file Musika JUCE_INFO_FILE)
    add_custom_command(OUTPUT "${musika_generated_dir}/Musika_resources.rc" APPEND DEPENDS "${musika_info_file}")
endif()

target_sources(Musika PRIVATE
    src/Main.cpp
    src/ProjectFileAssociation.cpp
    src/ProjectFileAssociation.h
    src/ui/MainWindow.cpp
    src/ui/StartupSplash.cpp
    src/ui/StartupSplash.h
    src/ui/MainWindowMedia.cpp
    src/ui/MainWindowMidi.cpp
    src/ui/MainWindowMidiMapping.cpp
    src/ui/MidiSettingsPanel.cpp
    src/ui/MidiSettingsPanel.h
    src/ui/MainWindowPlugins.cpp
    src/ui/MainWindowSettings.cpp
    src/ui/FileSettingsPanel.cpp
    src/ui/FileSettingsPanel.h
    src/ui/MainWindowWorkspace.cpp
    src/ui/Workspace.cpp
    src/ui/Workspace.h
    src/ui/WorkspaceIconButton.h
    src/ui/WorkspaceTheme.h
    src/ui/PluginWindowFrame.cpp
    src/ui/PluginWindowFrame.h
    src/ui/AudioMonitorComponent.cpp
    src/ui/AudioMonitorComponent.h
    src/ui/TopRibbonComponent.cpp
    src/ui/TopRibbonComponent.h
    src/ui/WorkspaceShortcuts.h
    src/ui/StepEntry.h
    src/ui/PatternRecording.h
    src/ui/TempoTapperDialog.cpp
    src/ui/TempoTapperDialog.h
    src/ui/TypingPiano.h
    src/ui/ViewportLayout.h
    src/ui/ChordPresets.h
    src/ui/MainWindow.h
    src/ui/BrowserModel.cpp
    src/ui/BrowserModel.h
    src/ui/BrowserThumbnails.cpp
    src/ui/BrowserThumbnails.h
    src/ui/BrowserPanel.cpp
    src/ui/BrowserPanel.h
    src/ui/ChannelRackComponent.cpp
    src/ui/ChannelRackComponent.h
    src/ui/ChannelIcons.h
    src/ui/ChannelCustomizeDialog.cpp
    src/ui/ChannelCustomizeDialog.h
    src/ui/PianoRollComponent.cpp
    src/ui/PianoRollComponent.h
    src/ui/MixerComponent.cpp
    src/ui/MixerComponent.h
    src/ui/EffectEditor.cpp
    src/ui/EffectEditor.h
    src/ui/HexionEditor.cpp
    src/ui/HexionEditor.h
    src/ui/OctaformEditor.cpp
    src/ui/OctaformEditor.h
    src/ui/KinetikEditor.cpp
    src/ui/KinetikEditor.h
    src/ui/ChannelSamplerEditor.cpp
    src/ui/ChannelSamplerEditor.h
    src/ui/AutomationClipEditor.cpp
    src/ui/AutomationClipEditor.h
    src/ui/AutomationUiHelper.h
    src/ui/PlaylistComponent.cpp
    src/ui/PlaylistComponent.h
)

target_link_libraries(Musika PRIVATE
    MusikaCore
    MusikaBranding
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

if(WIN32)
    target_link_libraries(Musika PRIVATE setupapi cfgmgr32 psapi)
endif()

# Installer Core Library (shared source list: /MD for MusikaTests, /MT static CRT
# for MusikaSetup so Setup.exe & MusikaMaintenance.exe run on clean Windows PCs
# without the VC++ Redistributable installed; intentionally omits
# src/storage/UserDataLayout.cpp to avoid duplicate symbols in MusikaTests)
set(MUSIKA_INSTALLER_CORE_SOURCES
    src/installer/InstallerTypes.h
    src/installer/PayloadArchive.cpp
    src/installer/PayloadArchive.h
    src/installer/Manifest.cpp
    src/installer/Manifest.h
    src/installer/GitHubUpdater.cpp
    src/installer/GitHubUpdater.h
    src/installer/WindowsIntegration.cpp
    src/installer/WindowsIntegration.h
    src/installer/InstallEngine.cpp
    src/installer/InstallEngine.h
)

add_library(MusikaInstallerCore STATIC ${MUSIKA_INSTALLER_CORE_SOURCES})

target_include_directories(MusikaInstallerCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(MusikaInstallerCore PUBLIC
    juce::juce_core
    juce::juce_data_structures
)
if(WIN32)
    target_link_libraries(MusikaInstallerCore PUBLIC
        winhttp
        bcrypt
        shell32
        ole32
        shlwapi
        advapi32
    )
endif()
target_link_libraries(MusikaInstallerCore PRIVATE juce::juce_recommended_config_flags)
target_compile_definitions(MusikaInstallerCore PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    MUSIKA_VERSION="${PROJECT_VERSION}"
)

# Unit Tests
enable_testing()
add_executable(MusikaTests
    tests/TransportControllerTests.cpp
    tests/MetronomeTests.cpp
    tests/DirectoryManagerTests.cpp
    tests/FileSettingsTests.cpp
    tests/BackupSchedulerTests.cpp
    tests/BackupStoreTests.cpp
    tests/UserDataLayoutTests.cpp
    tests/ExternalToolsTests.cpp
    tests/ProjectSerializerTests.cpp
    tests/SequencerTests.cpp
    tests/LiveMidiTests.cpp
    tests/ProductionWorkflowTests.cpp
    tests/EffectTests.cpp
    tests/HexionTests.cpp
    tests/OctaformTests.cpp
    tests/KinetikTests.cpp
    tests/MidiImporterTests.cpp
    tests/PianoRollComponentTests.cpp
    tests/PlaylistComponentTests.cpp
    tests/ChannelRackComponentTests.cpp
    tests/WorkspaceTests.cpp
    tests/StartupSplashTests.cpp
    tests/BrowserTests.cpp
    tests/AudioInputRecordingTests.cpp
    tests/ChannelSamplerTests.cpp
    tests/AutomationClipTests.cpp
    tests/PluginWindowTests.cpp
    tests/SampleProjectTests.cpp
    tests/InstallerTests.cpp
    src/ui/EffectEditor.cpp
    src/ui/HexionEditor.cpp
    src/ui/OctaformEditor.cpp
    src/ui/OctaformEditor.h
    src/ui/KinetikEditor.cpp
    src/ui/KinetikEditor.h
    src/ui/ChannelSamplerEditor.cpp
    src/ui/AutomationClipEditor.cpp
    src/ui/BrowserModel.cpp
    src/ui/BrowserThumbnails.cpp
    src/ui/BrowserPanel.cpp
    src/ui/ChannelRackComponent.cpp
    src/ui/ChannelCustomizeDialog.cpp
    src/ui/PianoRollComponent.cpp
    src/ui/MixerComponent.cpp
    src/ui/PlaylistComponent.cpp
    src/ui/TempoTapperDialog.cpp
    src/ui/Workspace.cpp
    src/ui/StartupSplash.cpp
    src/ui/StartupSplash.h
    src/ui/PluginWindowFrame.cpp
    src/ui/PluginWindowFrame.h
    src/ui/AudioMonitorComponent.cpp
    src/ui/TopRibbonComponent.cpp
    src/ui/FileSettingsPanel.cpp
)

target_compile_definitions(MusikaTests PRIVATE
    MUSIKA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(MusikaTests PRIVATE
    MusikaCore
    MusikaInstallerCore
    Catch2::Catch2WithMain
)

include(CTest)
list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)
catch_discover_tests(MusikaTests)

option(MUSIKA_BUILD_INSTALLER "Enable the Windows x64 MusikaInstaller target" OFF)
if(MUSIKA_BUILD_INSTALLER)
    if(WIN32)
        add_library(MusikaInstallerCoreStatic STATIC ${MUSIKA_INSTALLER_CORE_SOURCES})
        target_include_directories(MusikaInstallerCoreStatic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(MusikaInstallerCoreStatic PUBLIC
            juce::juce_core
            juce::juce_data_structures
            winhttp
            bcrypt
            shell32
            ole32
            shlwapi
            advapi32
        )
        target_link_libraries(MusikaInstallerCoreStatic PRIVATE juce::juce_recommended_config_flags)
        target_compile_definitions(MusikaInstallerCoreStatic PUBLIC
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            MUSIKA_VERSION="${PROJECT_VERSION}"
        )

        juce_add_binary_data(MusikaInstallerBranding
            HEADER_NAME MusikaInstallerBranding.h
            NAMESPACE MusikaInstallerBranding
            SOURCES
                assets/musika.png
                LICENSE
                NOTICE.md
        )

        juce_add_gui_app(MusikaSetup
            PRODUCT_NAME "Musika Studio Setup"
            COMPANY_NAME "MusikaAudio"
            ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/musika.png"
            VERSION "${PROJECT_VERSION}"
        )

        if(MSVC)
            set_target_properties(MusikaInstallerCoreStatic MusikaInstallerBranding MusikaSetup PROPERTIES
                MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
            )
        endif()

        target_compile_definitions(MusikaSetup PRIVATE
            MUSIKA_VERSION="${PROJECT_VERSION}"
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
        )

        if(TARGET MusikaSetup_rc_lib)
            get_target_property(musika_setup_generated_dir MusikaSetup JUCE_GENERATED_SOURCES_DIRECTORY)
            get_target_property(musika_setup_info_file MusikaSetup JUCE_INFO_FILE)
            add_custom_command(OUTPUT "${musika_setup_generated_dir}/MusikaSetup_resources.rc" APPEND DEPENDS "${musika_setup_info_file}")
        endif()

        target_sources(MusikaSetup PRIVATE
            src/installer/Main.cpp
            src/installer/ui/SetupTheme.h
            src/installer/ui/SetupWindow.cpp
            src/installer/ui/SetupWindow.h
            src/installer/ui/HubView.cpp
            src/installer/ui/HubView.h
            src/installer/ui/InstallWizardView.cpp
            src/installer/ui/InstallWizardView.h
            src/installer/ui/UpdateWizardView.cpp
            src/installer/ui/UpdateWizardView.h
            src/installer/ui/RepairWizardView.cpp
            src/installer/ui/RepairWizardView.h
            src/installer/ui/UninstallWizardView.cpp
            src/installer/ui/UninstallWizardView.h
        )

        target_link_libraries(MusikaSetup PRIVATE
            MusikaInstallerCoreStatic
            MusikaInstallerBranding
            juce::juce_gui_basics
            juce::juce_graphics
            juce::juce_core
            juce::juce_data_structures
            juce::juce_events
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags
            dwmapi
            user32
            gdi32
            shell32
            ole32
            winhttp
            bcrypt
            advapi32
            shlwapi
        )

        include(cmake/WindowsInstaller.cmake)
    else()
        message(FATAL_ERROR "MUSIKA_BUILD_INSTALLER is only supported on Windows x64.")
    endif()
endif()
