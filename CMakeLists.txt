cmake_minimum_required(VERSION 3.22)

if(POLICY CMP0177)
    cmake_policy(SET CMP0177 NEW)
endif()

# ============================================================================
# macOS: universal binary + minimum deployment target.
# These MUST be set before project()/the first target or they won't apply to
# the universal (arm64 + x86_64) build. Guarded so Linux/Windows are untouched.
# Overridable from the command line (e.g. a single-arch local dev build).
# ============================================================================
if(APPLE)
    if(NOT DEFINED CMAKE_OSX_ARCHITECTURES OR CMAKE_OSX_ARCHITECTURES STREQUAL "")
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING
            "macOS build architectures (universal by default)" FORCE)
    endif()
    if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET OR CMAKE_OSX_DEPLOYMENT_TARGET STREQUAL "")
        set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING
            "Minimum macOS version" FORCE)
    endif()
endif()

project(Distortion VERSION 2.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Option to specify JUCE path or fetch it
set(JUCE_PATH "" CACHE PATH "Path to JUCE installation")

# Try to find JUCE locally first, otherwise fetch it
if(JUCE_PATH AND EXISTS "${JUCE_PATH}/CMakeLists.txt")
    message(STATUS "Using JUCE from: ${JUCE_PATH}")
    add_subdirectory(${JUCE_PATH} ${CMAKE_BINARY_DIR}/JUCE)
elseif(EXISTS "${CMAKE_SOURCE_DIR}/../JUCE/CMakeLists.txt")
    message(STATUS "Using JUCE from: ${CMAKE_SOURCE_DIR}/../JUCE")
    add_subdirectory(${CMAKE_SOURCE_DIR}/../JUCE ${CMAKE_BINARY_DIR}/JUCE)
else()
    message(STATUS "Fetching JUCE from GitHub...")
    include(FetchContent)
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 7.0.12
        GIT_SHALLOW TRUE
        # JUCE 7.0.12 calls an API the macOS 15 SDK removed; see cmake/PatchJuce.cmake.
        # A JUCE_PATH or ../JUCE checkout is not patched.
        PATCH_COMMAND ${CMAKE_COMMAND} -DJUCE_SOURCE_DIR=<SOURCE_DIR>
                      -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/PatchJuce.cmake
    )
    FetchContent_MakeAvailable(JUCE)
endif()

# ============================================================================
# Neural Amp Modeler core: runs .nam profiles in place of the built-in clip types
# ============================================================================
# Both pinned. NAM Core's own CMakeLists builds its tools and tests, so it is
# only populated (SOURCE_SUBDIR points at a directory with no CMakeLists) and
# compiled below as an object library. Its sources need C++20; Sledge stays on
# C++17 and only includes NAM's headers, which are C++17-clean.
include(FetchContent)
FetchContent_Declare(
    nam_core
    GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG 0b3d3c97b0859a3a8c92a8628c4dd89a25eb5842
    GIT_SUBMODULES ""
    SOURCE_SUBDIR no-cmake-build
)
FetchContent_Declare(
    eigen
    URL https://gitlab.com/libeigen/eigen/-/archive/bc3b39870ecb690a623a3f49149a358b95c5781d/eigen-bc3b39870ecb690a623a3f49149a358b95c5781d.tar.gz
    URL_HASH SHA256=5f6557d1aca6e959a4b955c55f2935261fd30de59c0c79e35bc6d5cbe1de22d1
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR no-cmake-build
)
FetchContent_MakeAvailable(nam_core eigen)

file(GLOB NAM_CORE_SOURCES CONFIGURE_DEPENDS
    "${nam_core_SOURCE_DIR}/NAM/*.cpp"
    "${nam_core_SOURCE_DIR}/NAM/*/*.cpp")
# OBJECT, not STATIC: each architecture registers its config parser from a
# static initialiser in its own object file. Nothing references those objects,
# so a static archive would let the linker drop them and every model would fail
# to load with "No config parser registered". The plugin formats need one more
# step for the same reason; see the format loop after target_link_libraries(Distortion).
add_library(nam_core OBJECT ${NAM_CORE_SOURCES})
set_target_properties(nam_core PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON)   # linked into the VST3 shared module
# SYSTEM: Sledge builds with JUCE's strict warnings, which third-party headers
# would otherwise flood.
target_include_directories(nam_core SYSTEM PUBLIC
    "${nam_core_SOURCE_DIR}"
    "${nam_core_SOURCE_DIR}/NAM"
    "${nam_core_SOURCE_DIR}/Dependencies/nlohmann"
    "${eigen_SOURCE_DIR}")
# PUBLIC so every translation unit that sees NAM's headers agrees on them.
# EIGEN_MPL2_ONLY makes Eigen refuse to compile any of its LGPL-licensed code.
target_compile_definitions(nam_core PUBLIC NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST EIGEN_MPL2_ONLY)
if(MSVC)
    target_compile_definitions(nam_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(nam_core PRIVATE /bigobj)
endif()

# ============================================================================
# Auto-generate version header from git at build time
# ============================================================================
# Written into the build tree, not Source/, so a build never dirties the
# checkout. Every target that compiles the plugin sources picks it up through
# distortion_use_git_version() below.
set(DISTORTION_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")

# Older builds wrote the header into Source/, where it would now shadow the
# generated one (a quoted #include searches the including file's directory
# first). It is gitignored, so this only removes a stale build output.
if(EXISTS "${CMAKE_SOURCE_DIR}/Source/GitVersion.h")
    file(REMOVE "${CMAKE_SOURCE_DIR}/Source/GitVersion.h")
    message(STATUS "Removed stale Source/GitVersion.h (now generated in the build tree)")
endif()

find_package(Git QUIET)
if(GIT_FOUND)
    add_custom_target(GitVersion ALL
        COMMAND ${CMAKE_COMMAND}
            -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DOUTPUT_FILE=${DISTORTION_GENERATED_DIR}/GitVersion.h
            -DFALLBACK_VERSION=v${PROJECT_VERSION}
            -P ${CMAKE_SOURCE_DIR}/cmake/GitVersion.cmake
        BYPRODUCTS ${DISTORTION_GENERATED_DIR}/GitVersion.h
        COMMENT "Generating GitVersion.h from git..."
    )
else()
    file(WRITE ${DISTORTION_GENERATED_DIR}/GitVersion.h
        "#pragma once\n#define GIT_VERSION_STRING \"v${PROJECT_VERSION}\"\n")
endif()

function(distortion_use_git_version target)
    target_include_directories(${target} PRIVATE "${DISTORTION_GENERATED_DIR}")
    if(TARGET GitVersion)
        add_dependencies(${target} GitVersion)
    endif()
endfunction()

# Plugin sources (shared between plugin and tests)
set(PLUGIN_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/CustomKnob.cpp
    Source/CustomKnob.h
    Source/CyclingComboBox.h
    Source/LinearRamp.h
    Source/FactoryPresets.h
    Source/FilterCoeffs.h
    Source/ShapeFilter.h
    Source/DriveTaper.h
    Source/SubGuardSplitter.cpp
    Source/SubGuardSplitter.h
    Source/LegacyInputFilter.h
    Source/ProfileCardAnimation.h
    Source/XYPadFeedback.h
    Source/Diagnostics/AppPaths.h
    Source/Diagnostics/Report.h
    Source/Diagnostics/ITransport.h
    Source/Diagnostics/ReportStore.h
    Source/Diagnostics/ReportStore.cpp
    Source/Diagnostics/DiagnosticsSink.h
    Source/Diagnostics/ReportComposer.h
    Source/Diagnostics/ReportComposer.cpp
    Source/Diagnostics/ReportSender.h
    Source/Diagnostics/ReportSender.cpp
    Source/Diagnostics/ReportEndpoint.h
    Source/Diagnostics/CurlTransport.h
    Source/Diagnostics/CurlTransport.cpp
    Source/Diagnostics/Ping.h
    Source/Diagnostics/PingEndpoint.h
    Source/Diagnostics/PingSender.h
    Source/Diagnostics/PingSender.cpp
    Source/Nam/NamProfile.h
    Source/Nam/NamProfile.cpp
    Source/Nam/ResamplingIsland.h
    Source/Nam/ResamplingIsland.cpp
    Source/Nam/ProfileLibrary.h
    Source/Nam/ProfileLibrary.cpp
)

# Test sources
set(TEST_SOURCES
    Source/Tests/TestRunner.cpp
    Source/Tests/DistortionTests.cpp
    Source/Tests/DistortionTests.h
    Source/Tests/TestUtilities.h
    Source/RTAllocationGuard.h
    Source/RTAllocationGuard.cpp
)

# ============================================================================
# Main Plugin Target (VST3 + Standalone; + AU on macOS for Logic/GarageBand)
# ============================================================================
set(DISTORTION_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND DISTORTION_FORMATS AU)
endif()

juce_add_plugin(Distortion
    VERSION 2.5.0
    COMPANY_NAME "Monolit Beatz"
    BUNDLE_ID "com.monolitbeatz.MonolitDistortion"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Mbds
    PLUGIN_CODE Dist
    AU_MAIN_TYPE kAudioUnitType_Effect
    FORMATS ${DISTORTION_FORMATS}
    PRODUCT_NAME "Sledge Distortion"
    # Standalone app icon: the Monolit Beatz favicon mark redrawn at 1024 px from the website's
    # logo (the favicon itself is only 64 px). Not embedded in BinaryData.
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.png"
)

target_sources(Distortion PRIVATE ${PLUGIN_SOURCES})
distortion_use_git_version(Distortion)

# Generate JuceHeader.h for Projucer-style compatibility
juce_generate_juce_header(Distortion)

# Add binary data (background image)
juce_add_binary_data(DistortionData SOURCES
    Resources/ui_texture.png
    Resources/ui_texture_extreme.png
    "Resources/Logo Title.png"
    Resources/Orbitron-Bold.ttf
    Resources/Orbitron-Regular.ttf
)

target_compile_definitions(Distortion
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=1
        # dlopen libcurl at runtime instead of hard-linking it: no version-pinned .so
        # dependency for distribution, and a missing libcurl degrades the bug reporter
        # gracefully (network call returns null) rather than failing plugin load.
        JUCE_LOAD_CURL_SYMBOLS_LAZILY=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
)

target_link_libraries(Distortion
    PRIVATE
        DistortionData
        nam_core
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_plugin_client
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_core
        juce::juce_data_structures
        juce::juce_dsp
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Distortion itself is JUCE's shared-code static library, so the nam_core objects
# linked above land inside that archive, and the linker drops the unreferenced
# ones again when it builds each format: every architecture's registration goes
# with them. Link the objects straight into every format target as well. With
# all of them already defined, the archive's copies are never pulled in.
foreach(format IN LISTS DISTORTION_FORMATS)
    target_sources(Distortion_${format} PRIVATE $<TARGET_OBJECTS:nam_core>)
endforeach()

# ============================================================================
# Optional ASIO devices for the Standalone (Windows, opt-in)
# ============================================================================
# Off unless DISTORTION_ASIO_SDK_DIR points at Steinberg's ASIO SDK (the folder
# holding common/iasiodrv.h). The SDK is never committed. Steinberg offers it
# under GPLv3 (Sledge's own licence) or its proprietary agreement; publishing an
# ASIO build under the GPLv3 option also means following Steinberg's ASIO
# trademark and logo guidelines, which ship with the SDK.
set(DISTORTION_ASIO_SDK_DIR "" CACHE PATH
    "ASIO SDK root containing common/iasiodrv.h; empty builds without ASIO")
if(DISTORTION_ASIO_SDK_DIR)
    if(NOT WIN32)
        message(FATAL_ERROR "DISTORTION_ASIO_SDK_DIR is Windows-only")
    endif()
    if(NOT EXISTS "${DISTORTION_ASIO_SDK_DIR}/common/iasiodrv.h")
        message(FATAL_ERROR "No common/iasiodrv.h under DISTORTION_ASIO_SDK_DIR: ${DISTORTION_ASIO_SDK_DIR}")
    endif()
    # juce_audio_devices compiles into the shared code, so the VST3 carries the
    # ASIO backend too; only the Standalone ever opens a device with it.
    target_compile_definitions(Distortion PUBLIC JUCE_ASIO=1)
    target_include_directories(Distortion SYSTEM PRIVATE "${DISTORTION_ASIO_SDK_DIR}/common")
    message(STATUS "ASIO enabled from ${DISTORTION_ASIO_SDK_DIR}")
endif()

# ============================================================================
# Post-build: Fix invalid JSON in VST3 moduleinfo.json
# JUCE generates JSON with trailing commas which breaks some DAWs
# ============================================================================
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_custom_command(TARGET Distortion_VST3 POST_BUILD
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/scripts/fix_moduleinfo_json.py"
                "${CMAKE_BINARY_DIR}/Distortion_artefacts/$<CONFIG>/VST3" --all
        COMMENT "Fixing moduleinfo.json trailing commas..."
        VERBATIM
    )
endif()

# ============================================================================
# Post-build: embed LICENSE + THIRD-PARTY-NOTICES.md inside each bundle
# ============================================================================
# The GPL, the Orbitron OFL and the Steinberg VST3 BSD notice all bind *binary*
# distributions, so the terms must survive installation rather than only sitting
# beside the bundle inside an archive. Contents/Resources is where JUCE already
# writes moduleinfo.json, and putting them there means every channel inherits
# them for free: the Windows installer copies the bundle recursively, the macOS
# .pkg stages built bundles as its payload, and all three archives contain the
# bundle. Adding a distribution channel therefore needs no extra licence wiring.
set(DISTORTION_LICENCE_FILES
    "${CMAKE_SOURCE_DIR}/LICENSE"
    "${CMAKE_SOURCE_DIR}/THIRD-PARTY-NOTICES.md"
)

function(distortion_embed_licences target bundle_dir)
    if(NOT TARGET ${target})
        return()
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${bundle_dir}/Contents/Resources"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DISTORTION_LICENCE_FILES}
                "${bundle_dir}/Contents/Resources"
        COMMENT "Embedding LICENSE + THIRD-PARTY-NOTICES.md into ${target}"
        VERBATIM
    )
    # Factory NAM profiles ride along in the same folder; the plugin copies them
    # into the user's profile library on first run (ProfileLibrary::seedFactory).
    # Each one's licence and credit is in THIRD-PARTY-NOTICES.md.
    if(IS_DIRECTORY "${CMAKE_SOURCE_DIR}/Resources/Profiles")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/Resources/Profiles"
                    "${bundle_dir}/Contents/Resources/Profiles"
            COMMENT "Embedding factory NAM profiles into ${target}"
            VERBATIM
        )
    endif()
endfunction()

set(DISTORTION_ARTEFACTS "${CMAKE_BINARY_DIR}/Distortion_artefacts/$<CONFIG>")
distortion_embed_licences(Distortion_VST3
    "${DISTORTION_ARTEFACTS}/VST3/Sledge Distortion.vst3")
if(APPLE)
    # AU and Standalone are real bundles only on Apple; on Windows and Linux the
    # standalone is a bare executable and is not shipped to users anyway.
    distortion_embed_licences(Distortion_AU
        "${DISTORTION_ARTEFACTS}/AU/Sledge Distortion.component")
    distortion_embed_licences(Distortion_Standalone
        "${DISTORTION_ARTEFACTS}/Standalone/Sledge Distortion.app")
endif()

# ============================================================================
# Test Runner Target (Console Application)
# ============================================================================
juce_add_console_app(DistortionTests
    COMPANY_NAME "Monolit Beatz"
    BUNDLE_ID "com.monolitbeatz.MonolitDistortionTests"
    PRODUCT_NAME "DistortionTests"
)

target_sources(DistortionTests PRIVATE
    ${PLUGIN_SOURCES}
    ${TEST_SOURCES}
)
distortion_use_git_version(DistortionTests)

# Generate JuceHeader.h for Projucer-style compatibility
juce_generate_juce_header(DistortionTests)

target_compile_definitions(DistortionTests
    PRIVATE
        JUCE_DEBUG=1
        JucePlugin_Name="Distortion"
        JucePlugin_IsSynth=0
        JucePlugin_WantsMidiInput=0
        JucePlugin_ProducesMidiOutput=0
        JucePlugin_IsMidiEffect=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_STANDALONE_APPLICATION=1
        DISTORTION_RT_GUARD=1
        DISTORTION_UNIT_TEST=1
        # NAM Core's own example models serve as profile fixtures (MIT, see THIRD-PARTY-NOTICES).
        DISTORTION_NAM_TEST_MODELS_DIR="${nam_core_SOURCE_DIR}/example_models"
        # The factory profiles the bundles ship; every one must load.
        DISTORTION_FACTORY_PROFILES_DIR="${CMAKE_SOURCE_DIR}/Resources/Profiles"
        # Golden audio references (GoldenAudioTests), read from the source tree.
        DISTORTION_TEST_AUDIO_DIR="${CMAKE_SOURCE_DIR}/Resources/TestAudio"
)

target_link_libraries(DistortionTests
    PRIVATE
        DistortionData
        nam_core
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
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# ============================================================================
# Custom target to run tests
# ============================================================================
add_custom_target(run_tests
    COMMAND DistortionTests
    DEPENDS DistortionTests
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Running Distortion Tests..."
)

# ============================================================================
# Offline Render Harness (Console Application)
# Headless tool to render audio through the real PluginProcessor and to verify
# the Sub Guard crossover is magnitude-flat. See Source/Tools/RenderHarness.cpp.
# ============================================================================
juce_add_console_app(DistortionRender
    COMPANY_NAME "Monolit Beatz"
    BUNDLE_ID "com.monolitbeatz.MonolitDistortionRender"
    PRODUCT_NAME "DistortionRender"
)

target_sources(DistortionRender PRIVATE
    ${PLUGIN_SOURCES}
    Source/Tools/RenderHarness.cpp
)
distortion_use_git_version(DistortionRender)

juce_generate_juce_header(DistortionRender)

target_compile_definitions(DistortionRender
    PRIVATE
        JucePlugin_Name="Distortion"
        JucePlugin_IsSynth=0
        JucePlugin_WantsMidiInput=0
        JucePlugin_ProducesMidiOutput=0
        JucePlugin_IsMidiEffect=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_STANDALONE_APPLICATION=1
)

target_link_libraries(DistortionRender
    PRIVATE
        DistortionData
        nam_core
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
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# ============================================================================
# DistortionBench: per-block CPU timing and the CI instruction-count gate's
# measured region (Source/Tools/BenchHarness.cpp, scripts/bench_ab.py,
# scripts/bench_instructions.py). Build it in Release.
# ============================================================================
juce_add_console_app(DistortionBench
    COMPANY_NAME "Monolit Beatz"
    BUNDLE_ID "com.monolitbeatz.MonolitDistortionBench"
    PRODUCT_NAME "DistortionBench"
)

target_sources(DistortionBench PRIVATE
    ${PLUGIN_SOURCES}
    Source/Tools/BenchHarness.cpp
)
distortion_use_git_version(DistortionBench)

juce_generate_juce_header(DistortionBench)

target_compile_definitions(DistortionBench
    PRIVATE
        JucePlugin_Name="Distortion"
        JucePlugin_IsSynth=0
        JucePlugin_WantsMidiInput=0
        JucePlugin_ProducesMidiOutput=0
        JucePlugin_IsMidiEffect=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_STANDALONE_APPLICATION=1
)

target_link_libraries(DistortionBench
    PRIVATE
        DistortionData
        nam_core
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
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# ============================================================================
# DistortionUiSnapshot
# Headless tool that paints the real PluginEditor into PNGs at every window
# scale, with no host window to shift or clip it. See Source/Tools/UiSnapshot.cpp.
# ============================================================================
juce_add_console_app(DistortionUiSnapshot
    COMPANY_NAME "Monolit Beatz"
    BUNDLE_ID "com.monolitbeatz.MonolitDistortionUiSnapshot"
    PRODUCT_NAME "DistortionUiSnapshot"
)

target_sources(DistortionUiSnapshot PRIVATE
    ${PLUGIN_SOURCES}
    Source/Tools/UiSnapshot.cpp
)
distortion_use_git_version(DistortionUiSnapshot)

juce_generate_juce_header(DistortionUiSnapshot)

target_compile_definitions(DistortionUiSnapshot
    PRIVATE
        # Tool-only: lets the harness pump the message loop so timer-driven
        # animations (the EXTREME crack fade) settle before a frame is captured.
        JUCE_MODAL_LOOPS_PERMITTED=1
        # Tool-only: exposes PluginEditor::setDataRootOverride so the harness
        # renders from settings it owns instead of the machine's saved state.
        DISTORTION_UI_SNAPSHOT=1
        JucePlugin_Name="Distortion"
        JucePlugin_IsSynth=0
        JucePlugin_WantsMidiInput=0
        JucePlugin_ProducesMidiOutput=0
        JucePlugin_IsMidiEffect=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_STANDALONE_APPLICATION=1
)

target_link_libraries(DistortionUiSnapshot
    PRIVATE
        DistortionData
        nam_core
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
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# ============================================================================
# Soak / Multi-Instance Harness (Console Application)
# Headless stress tool for the DoD 24h-stress and 10+-instance shipping gates.
# See Source/Tools/SoakHarness.cpp.
# ============================================================================
juce_add_console_app(DistortionSoak
    COMPANY_NAME "Monolit Beatz"
    BUNDLE_ID "com.monolitbeatz.MonolitDistortionSoak"
    PRODUCT_NAME "DistortionSoak"
)

target_sources(DistortionSoak PRIVATE
    ${PLUGIN_SOURCES}
    Source/Tools/SoakHarness.cpp
)
distortion_use_git_version(DistortionSoak)

juce_generate_juce_header(DistortionSoak)

target_compile_definitions(DistortionSoak
    PRIVATE
        JucePlugin_Name="Distortion"
        JucePlugin_IsSynth=0
        JucePlugin_WantsMidiInput=0
        JucePlugin_ProducesMidiOutput=0
        JucePlugin_IsMidiEffect=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_STANDALONE_APPLICATION=1
)

target_link_libraries(DistortionSoak
    PRIVATE
        DistortionData
        nam_core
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
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# ============================================================================
# Measurement Harness (Console Application)
# Objective measurements (aliasing, drive curve) of the real PluginProcessor.
# See Source/Tools/MeasureHarness.cpp; the analysis is Source/Tools/Measure.h.
# ============================================================================
juce_add_console_app(DistortionMeasure
    COMPANY_NAME "Monolit Beatz"
    BUNDLE_ID "com.monolitbeatz.MonolitDistortionMeasure"
    PRODUCT_NAME "DistortionMeasure"
)

target_sources(DistortionMeasure PRIVATE
    ${PLUGIN_SOURCES}
    Source/Tools/MeasureHarness.cpp
)
distortion_use_git_version(DistortionMeasure)

juce_generate_juce_header(DistortionMeasure)

target_compile_definitions(DistortionMeasure
    PRIVATE
        JucePlugin_Name="Distortion"
        JucePlugin_IsSynth=0
        JucePlugin_WantsMidiInput=0
        JucePlugin_ProducesMidiOutput=0
        JucePlugin_IsMidiEffect=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_STANDALONE_APPLICATION=1
)

target_link_libraries(DistortionMeasure
    PRIVATE
        DistortionData
        nam_core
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
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

# ============================================================================
# Install targets
# ============================================================================
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Install VST3 to user's VST3 directory on Linux
    install(DIRECTORY ${CMAKE_BINARY_DIR}/Distortion_artefacts/${CMAKE_BUILD_TYPE}/VST3/
            DESTINATION "$ENV{HOME}/.vst3"
            USE_SOURCE_PERMISSIONS)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    # Install VST3 to user's VST3 directory on macOS
    install(DIRECTORY ${CMAKE_BINARY_DIR}/Distortion_artefacts/${CMAKE_BUILD_TYPE}/VST3/
            DESTINATION "$ENV{HOME}/Library/Audio/Plug-Ins/VST3"
            USE_SOURCE_PERMISSIONS)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    # Install VST3 to Common Files on Windows
    install(DIRECTORY ${CMAKE_BINARY_DIR}/Distortion_artefacts/${CMAKE_BUILD_TYPE}/VST3/
            DESTINATION "$ENV{COMMONPROGRAMFILES}/VST3"
            USE_SOURCE_PERMISSIONS)
endif()

# Custom target to build and install in one step
add_custom_target(build_install
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target Distortion_VST3 -j --clean-first
    COMMAND ${CMAKE_COMMAND} --install ${CMAKE_BINARY_DIR}
    COMMAND ${CMAKE_COMMAND} -E echo "Installation complete! VST3 installed successfully."
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Building and installing Distortion VST3..."
)
