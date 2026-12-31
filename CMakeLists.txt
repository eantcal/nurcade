cmake_minimum_required(VERSION 3.20)

project(nuRCADE
    VERSION 1.2.0
    DESCRIPTION "New (nu) Raycasting Classic Arcade Development Engine"
    LANGUAGES CXX)

if(WIN32)
    enable_language(RC)
elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "nuRCADE targets Windows and Linux.")
endif()

include(CTest)
include(FetchContent)

option(NURCADE_ENABLE_NEURAL_TTS
    "Use sherpa-onnx neural TTS when the library and a runtime model are available"
    ON)
option(NURCADE_FETCH_NEURAL_TTS
    "Download the official sherpa-onnx Windows SDK and default Piper voice when needed"
    ON)

if(MSVC AND MSVC_VERSION GREATER_EQUAL 1950)
    set(CMAKE_CXX_COMPILE_FEATURES
        cxx_std_98
        cxx_std_11
        cxx_range_for
        cxx_std_14
        cxx_std_17
        cxx_std_20
        cxx_std_23)
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/std:c++20>")
else()
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()

set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(nlohmann_json)

set(NURCADE_ENGINE_SOURCES
    src/engine/ActorSounds.cpp
    src/engine/ActorSystem.cpp
    src/engine/ActorTactics.cpp
    src/engine/AmmoCounter.cpp
    src/engine/Arsenal.cpp
    src/engine/Cheats.cpp
    src/engine/Checkpoint.cpp
    src/engine/BodyFall.cpp
    src/engine/Combat.cpp
    src/engine/Companion.cpp
    src/engine/Footing.cpp
    src/engine/Footsteps.cpp
    src/engine/CampaignMap.cpp
    src/engine/GameInfo.cpp
    src/engine/GifWriter.cpp
    src/engine/Guide.cpp
    src/engine/Hud.cpp
    src/engine/Instruments.cpp
    src/engine/LandingIntro.cpp
    src/engine/Lifts.cpp
    src/engine/MapHologram.cpp
    src/engine/Recording.cpp
    src/engine/MenuBar.cpp
    src/engine/Mission.cpp
    src/engine/Portals.cpp
    src/engine/ItalianTexts.cpp
    src/engine/Language.cpp
    src/engine/MissionPanel.cpp
    src/engine/PauseMenu.cpp
    src/engine/SavedGame.cpp
    src/engine/MissionSummary.cpp
    src/engine/OggVorbisDecoder.cpp
    src/engine/Pickups.cpp
    src/engine/Plasma.cpp
    src/engine/Player.cpp
    src/engine/RayCaster.cpp
    src/engine/RaycastEngine.cpp
    src/engine/SceneLoader.cpp
    src/engine/SpriteCollection.cpp
    src/engine/SpriteLooks.cpp
    src/engine/SpriteManager.cpp
    src/engine/SpriteMetadataLoader.cpp
    src/engine/SpriteSet.cpp
    src/engine/LogoPicture.cpp
    src/engine/TitleScreen.cpp
    src/engine/ScopeView.cpp
    src/engine/ViewWeapon.cpp
    src/engine/Voice.cpp
    src/engine/WorldJsonLoader.cpp
    src/engine/WorldMeshBuilder.cpp
    src/engine/WorldMap.cpp)

set(NURCADE_ENGINE_HEADERS
    src/engine/AboutText.h
    src/engine/ActorSounds.h
    src/engine/ActorLauncher.h
    src/engine/ActorSystem.h
    src/engine/ActorTactics.h
    src/engine/Arsenal.h
    src/engine/AssetPath.h
    src/engine/Cheats.h
    src/engine/Campaign.h
    src/engine/Checkpoint.h
    src/engine/Color.h
    src/engine/ColumnDepthBuffer.h
    src/engine/Combat.h
    src/engine/Difficulty.h
    src/engine/EventText.h
    src/engine/Footing.h
    src/engine/Footsteps.h
    src/engine/CampaignMap.h
    src/engine/GameInfo.h
    src/engine/GifWriter.h
    src/engine/FrameBuffer.h
    src/engine/Hud.h
    src/engine/Companion.h
    src/engine/Guide.h
    src/engine/GuideRoute.h
    src/engine/GuideYield.h
    src/engine/HudCanvas.h
    src/engine/JsonFields.h
    src/engine/Instruments.h
    src/engine/LandingIntro.h
    src/engine/Lifts.h
    src/engine/ViewTilt.h
    src/engine/MapHologram.h
    src/engine/Recording.h
    src/engine/MenuBar.h
    src/engine/Mission.h
    src/engine/ItalianTexts.h
    src/engine/Language.h
    src/engine/MissionPanel.h
    src/engine/PauseMenu.h
    src/engine/SavedGame.h
    src/engine/MissionSummary.h
    src/engine/OggVorbisDecoder.h
    src/engine/Pickups.h
    src/engine/Player.h
    src/engine/PlayerLife.h
    src/engine/MapCell.h
    src/engine/RayCaster.h
    src/engine/RaycastEngine.h
    src/engine/RenderSceneView.h
    src/engine/SpriteModel.h
    src/engine/SceneLoader.h
    src/engine/Sprite.h
    src/engine/SpriteMotion.h
    src/engine/SpriteCollection.h
    src/engine/SpriteLooks.h
    src/engine/SpriteManager.h
    src/engine/SpriteMetadataLoader.h
    src/engine/SpriteSet.h
    src/engine/SpriteProjection.h
    src/engine/TextCompare.h
    src/engine/LogoPicture.h
    src/engine/TitleScreen.h
    src/engine/Texture.h
    src/engine/ViewWeapon.h
    src/engine/Voice.h
    src/engine/WorldBlock.h
    src/engine/WorldJsonLoader.h
    src/engine/WorldMeshBuilder.h
    src/engine/WorldMap.h)

set(NURCADE_WIN_SUPPORT_SOURCES
    src/win/AudioMixer.cpp
    src/win/AudioSession.cpp
    src/win/BackgroundMusicPlayer.cpp
    src/win/D2dPresenter.cpp
    src/win/DdxDevice.cpp
    src/win/GdiHudCanvas.cpp
    src/win/GdiHologramTools.cpp
    src/win/LoadingScreen.cpp
    src/win/PlayerCapture.cpp
    src/render/OpenGLRenderer.cpp
    src/win/SoundEffectPlayer.cpp
    src/win/SoundFile.cpp
    src/win/TextToSpeechPlayer.cpp
    src/win/WinFramePresenter.cpp
    src/win/WglSurface.cpp
    src/win/WinTextureLoader.cpp)

set(NURCADE_WIN_SUPPORT_HEADERS
    src/win/AudioMixer.h
    src/win/AudioSession.h
    src/win/BackgroundMusicPlayer.h
    src/win/D2dPresenter.h
    src/win/DdxDevice.h
    src/win/GdiHudCanvas.h
    src/win/GdiHologramTools.h
    src/win/LoadingScreen.h
    src/win/PlayerCapture.h
    src/render/OpenGLDaylight.h
    src/render/OpenGLRenderer.h
    src/render/OpenGLSurface.h
    src/render/TextureLoader.h
    src/win/SoundEffectPlayer.h
    src/win/SoundFile.h
    src/win/TextToSpeechPlayer.h
    src/win/WinFramePresenter.h
    src/win/WinTextureLoader.h)

# A finished game builds the player under its own name, with its own pictures.
set(NURCADE_PLAYER_NAME "nuRCADEPlayer" CACHE STRING "File name of the player, without .exe")
set(NURCADE_PLAYER_TITLE "nuRCADE Player" CACHE STRING "Title of the window until a game sets its own")
set(NURCADE_PLAYER_ICON "${CMAKE_CURRENT_SOURCE_DIR}/nuRCADE.ico" CACHE FILEPATH "Icon of the player")
set(NURCADE_PLAYER_SMALL_ICON "${CMAKE_CURRENT_SOURCE_DIR}/nuRCADE-small.ico" CACHE FILEPATH "Icon of the window")
set(NURCADE_PLAYER_LOADING_LOGO "${CMAKE_CURRENT_SOURCE_DIR}/branding/nurcade-loading.png" CACHE FILEPATH
    "PNG with transparency for the loading screen: a square one, or a wide one that shows the title")
configure_file(cmake/PlayerBrand.h.in "${CMAKE_CURRENT_BINARY_DIR}/brand/PlayerBrand.h" @ONLY)

set(NURCADE_DEMO_SOURCES
    src/app/nuRCADE.cpp
    nuRCADE.rc)

set(NURCADE_DEMO_HEADERS
    src/app/3ddemoconfig.h
    src/app/nuRCADE.h
    src/app/SimulationClock.h
    src/app/VirtualClock.h
    nuRCADE-resource.h)

file(GLOB_RECURSE NURCADE_RESOURCE_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/res/worlds/*"
    "${CMAKE_CURRENT_SOURCE_DIR}/res/examples/*")
list(FILTER NURCADE_RESOURCE_FILES EXCLUDE REGEX "/worlds/demo_embedded/(coastal[.]world[.]json|props)(/|$)")

add_library(nuRCADEEngine STATIC
    ${NURCADE_ENGINE_SOURCES}
    ${NURCADE_ENGINE_HEADERS})

target_include_directories(nuRCADEEngine PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine")

target_compile_definitions(nuRCADEEngine PUBLIC
    $<$<BOOL:${WIN32}>:WIN32>
    $<$<BOOL:${WIN32}>:_MBCS>
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<NOT:$<CONFIG:Debug>>:NDEBUG>)

target_link_libraries(nuRCADEEngine PUBLIC
    nlohmann_json::nlohmann_json)

if(NOT WIN32)
    include(cmake/Linux.cmake)
    if(BUILD_TESTING)
        include(cmake/EngineTests.cmake)
    endif()
    return()
endif()

add_library(nuRCADEWinSupport STATIC
    ${NURCADE_WIN_SUPPORT_SOURCES}
    ${NURCADE_WIN_SUPPORT_HEADERS})

set(NURCADE_SHERPA_ONNX_TARGET "")
set(NURCADE_SHERPA_ONNX_RUNTIME_DIR "")
set(NURCADE_SHERPA_ONNX_RUNTIME_DIRS "")
set(NURCADE_TTS_MODEL_DIR "")
set(NURCADE_MORE_VOICES "")
if(NURCADE_ENABLE_NEURAL_TTS)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(SHERPA_ONNX QUIET IMPORTED_TARGET sherpa-onnx)
        if(TARGET PkgConfig::SHERPA_ONNX)
            set(NURCADE_SHERPA_ONNX_TARGET PkgConfig::SHERPA_ONNX)
        endif()
    endif()

    if(NOT NURCADE_SHERPA_ONNX_TARGET)
        find_path(SHERPA_ONNX_INCLUDE_DIR
            NAMES sherpa-onnx/c-api/c-api.h
            HINTS ENV SHERPA_ONNX_ROOT
            PATH_SUFFIXES include)
        find_library(SHERPA_ONNX_C_API_LIBRARY
            NAMES sherpa-onnx-c-api
            HINTS ENV SHERPA_ONNX_ROOT
            PATH_SUFFIXES lib)
        if(SHERPA_ONNX_INCLUDE_DIR AND SHERPA_ONNX_C_API_LIBRARY)
            get_filename_component(NURCADE_SHERPA_LIBRARY_DIR
                "${SHERPA_ONNX_C_API_LIBRARY}" DIRECTORY)
            get_filename_component(NURCADE_SHERPA_ROOT_HINT
                "${NURCADE_SHERPA_LIBRARY_DIR}" DIRECTORY)
            add_library(nuRCADESherpaOnnx UNKNOWN IMPORTED)
            set_target_properties(nuRCADESherpaOnnx PROPERTIES
                IMPORTED_LOCATION "${SHERPA_ONNX_C_API_LIBRARY}"
                INTERFACE_INCLUDE_DIRECTORIES "${SHERPA_ONNX_INCLUDE_DIR}")
            set(NURCADE_SHERPA_ONNX_TARGET nuRCADESherpaOnnx)
            set(NURCADE_SHERPA_ONNX_RUNTIME_DIRS
                "${NURCADE_SHERPA_ROOT_HINT}/bin"
                "${NURCADE_SHERPA_LIBRARY_DIR}")
        endif()
    endif()

    if(NOT NURCADE_SHERPA_ONNX_TARGET
        AND NURCADE_FETCH_NEURAL_TTS
        AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(NURCADE_SHERPA_VERSION "1.13.3")
        set(NURCADE_SHERPA_ARCHIVE
            "${CMAKE_BINARY_DIR}/_deps/downloads/sherpa-onnx-${NURCADE_SHERPA_VERSION}.tar.bz2")
        set(NURCADE_SHERPA_EXTRACT_DIR
            "${CMAKE_BINARY_DIR}/_deps/sherpa-onnx-sdk")
        set(NURCADE_SHERPA_ROOT
            "${NURCADE_SHERPA_EXTRACT_DIR}/sherpa-onnx-v${NURCADE_SHERPA_VERSION}-win-x64-shared-MD-Release")
        if(NOT EXISTS "${NURCADE_SHERPA_ARCHIVE}")
            file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/_deps/downloads")
            file(DOWNLOAD
                "https://github.com/k2-fsa/sherpa-onnx/releases/download/v${NURCADE_SHERPA_VERSION}/sherpa-onnx-v${NURCADE_SHERPA_VERSION}-win-x64-shared-MD-Release.tar.bz2"
                "${NURCADE_SHERPA_ARCHIVE}"
                EXPECTED_HASH SHA256=6491877a599a4c5a33e5568c8a22f86fc376dc25a2bc49b95373bbf0dd0a12c8
                SHOW_PROGRESS
                TLS_VERIFY ON)
        endif()
        if(NOT EXISTS "${NURCADE_SHERPA_ROOT}/include/sherpa-onnx/c-api/c-api.h")
            file(REMOVE_RECURSE "${NURCADE_SHERPA_EXTRACT_DIR}")
            file(MAKE_DIRECTORY "${NURCADE_SHERPA_EXTRACT_DIR}")
            file(ARCHIVE_EXTRACT
                INPUT "${NURCADE_SHERPA_ARCHIVE}"
                DESTINATION "${NURCADE_SHERPA_EXTRACT_DIR}")
        endif()

        add_library(nuRCADESherpaOnnx SHARED IMPORTED)
        set_target_properties(nuRCADESherpaOnnx PROPERTIES
            IMPORTED_IMPLIB "${NURCADE_SHERPA_ROOT}/lib/sherpa-onnx-c-api.lib"
            IMPORTED_LOCATION "${NURCADE_SHERPA_ROOT}/bin/sherpa-onnx-c-api.dll"
            INTERFACE_INCLUDE_DIRECTORIES "${NURCADE_SHERPA_ROOT}/include")
        set(NURCADE_SHERPA_ONNX_TARGET nuRCADESherpaOnnx)
        set(NURCADE_SHERPA_ONNX_RUNTIME_DIR "${NURCADE_SHERPA_ROOT}/lib")
        set(NURCADE_SHERPA_ONNX_RUNTIME_DIRS
            "${NURCADE_SHERPA_ROOT}/bin"
            "${NURCADE_SHERPA_ROOT}/lib")
    endif()

    if(NURCADE_SHERPA_ONNX_TARGET AND NURCADE_FETCH_NEURAL_TTS)
        set(NURCADE_TTS_MODEL_ARCHIVE
            "${CMAKE_BINARY_DIR}/_deps/downloads/vits-piper-en_GB-alan-medium-int8.tar.bz2")
        set(NURCADE_TTS_MODEL_EXTRACT_DIR
            "${CMAKE_BINARY_DIR}/_deps/sherpa-onnx-model")
        set(NURCADE_TTS_MODEL_DIR
            "${NURCADE_TTS_MODEL_EXTRACT_DIR}/vits-piper-en_GB-alan-medium-int8")
        if(NOT EXISTS "${NURCADE_TTS_MODEL_ARCHIVE}")
            file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/_deps/downloads")
            file(DOWNLOAD
                "https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/vits-piper-en_GB-alan-medium-int8.tar.bz2"
                "${NURCADE_TTS_MODEL_ARCHIVE}"
                EXPECTED_HASH SHA256=f0b2526c9600657141ccbbe412f6159dceedab5bab4ba4e8857d9443acb50de4
                SHOW_PROGRESS
                TLS_VERIFY ON)
        endif()
        if(NOT EXISTS "${NURCADE_TTS_MODEL_DIR}/en_GB-alan-medium.onnx")
            file(REMOVE_RECURSE "${NURCADE_TTS_MODEL_EXTRACT_DIR}")
            file(MAKE_DIRECTORY "${NURCADE_TTS_MODEL_EXTRACT_DIR}")
            file(ARCHIVE_EXTRACT
                INPUT "${NURCADE_TTS_MODEL_ARCHIVE}"
                DESTINATION "${NURCADE_TTS_MODEL_EXTRACT_DIR}")
        endif()

        # The Italian voices share the pronunciation data of the English one.
        foreach(NURCADE_VOICE IN ITEMS
                "it_IT-paola-medium 2b975ed305391c056944a4dde67ee754dd824099503a860295bb4c1d724662d8"
                "it_IT-riccardo-x_low afc2ea457fd45420dbdd87db4b3927b4fc97b00511964d474bb43e03092d37c1")
            string(REPLACE " " ";" NURCADE_VOICE "${NURCADE_VOICE}")
            list(GET NURCADE_VOICE 0 NURCADE_VOICE_NAME)
            list(GET NURCADE_VOICE 1 NURCADE_VOICE_HASH)
            set(NURCADE_VOICE_ARCHIVE
                "${CMAKE_BINARY_DIR}/_deps/downloads/vits-piper-${NURCADE_VOICE_NAME}-int8.tar.bz2")
            set(NURCADE_VOICE_DIR
                "${CMAKE_BINARY_DIR}/_deps/voices/vits-piper-${NURCADE_VOICE_NAME}-int8")
            if(NOT EXISTS "${NURCADE_VOICE_DIR}/${NURCADE_VOICE_NAME}.onnx")
                file(DOWNLOAD
                    "https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/vits-piper-${NURCADE_VOICE_NAME}-int8.tar.bz2"
                    "${NURCADE_VOICE_ARCHIVE}"
                    EXPECTED_HASH SHA256=${NURCADE_VOICE_HASH}
                    SHOW_PROGRESS
                    TLS_VERIFY ON)
                file(ARCHIVE_EXTRACT
                    INPUT "${NURCADE_VOICE_ARCHIVE}"
                    DESTINATION "${CMAKE_BINARY_DIR}/_deps/voices")
            endif()
            list(APPEND NURCADE_MORE_VOICES "${NURCADE_VOICE_NAME}")
        endforeach()
    endif()
endif()

target_include_directories(nuRCADEWinSupport PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/render"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/win"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine")

target_link_libraries(nuRCADEWinSupport PUBLIC
    nuRCADEEngine
    ddraw
    dxguid
    d2d1
    opengl32
    ole32
    mfplat
    mfreadwrite
    mfuuid
    winmm
    xaudio2
    windowscodecs
    sapi)

if(NURCADE_SHERPA_ONNX_TARGET)
    target_link_libraries(nuRCADEWinSupport PRIVATE
        ${NURCADE_SHERPA_ONNX_TARGET})
    target_compile_definitions(nuRCADEWinSupport PRIVATE
        NURCADE_HAS_SHERPA_ONNX_TTS=1)
    message(STATUS "nuRCADE neural TTS: sherpa-onnx enabled")
elseif(NURCADE_ENABLE_NEURAL_TTS)
    message(STATUS "nuRCADE neural TTS: sherpa-onnx not found; using Windows SAPI")
else()
    message(STATUS "nuRCADE neural TTS: disabled; using Windows SAPI")
endif()

target_compile_definitions(nuRCADEWinSupport PUBLIC
    WIN32
    _WINDOWS
    _MBCS
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<NOT:$<CONFIG:Debug>>:NDEBUG>)

add_executable(nuRCADEPlayer WIN32
    ${NURCADE_DEMO_SOURCES}
    ${NURCADE_DEMO_HEADERS}
    nuRCADE-small.ico
    nuRCADE.ico
    ${NURCADE_RESOURCE_FILES})
set_source_files_properties(nuRCADE.rc PROPERTIES OBJECT_DEPENDS
    "${NURCADE_PLAYER_ICON};${NURCADE_PLAYER_SMALL_ICON};${NURCADE_PLAYER_LOADING_LOGO}")

target_include_directories(nuRCADEPlayer PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/brand"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/app"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/win")

target_compile_definitions(nuRCADEPlayer PRIVATE
    WIN32
    _WINDOWS
    _MBCS
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<NOT:$<CONFIG:Debug>>:NDEBUG>)

target_link_libraries(nuRCADEPlayer PRIVATE
    nuRCADEEngine
    nuRCADEWinSupport
    comdlg32
    msimg32
    odbc32
    odbccp32)

set_target_properties(nuRCADEPlayer PROPERTIES
    OUTPUT_NAME "${NURCADE_PLAYER_NAME}"
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

if(NURCADE_SHERPA_ONNX_RUNTIME_DIRS)
    set(NURCADE_SHERPA_ONNX_DLLS "")
    foreach(NURCADE_SHERPA_ONNX_RUNTIME_DIR IN LISTS NURCADE_SHERPA_ONNX_RUNTIME_DIRS)
        file(GLOB NURCADE_SHERPA_ONNX_RUNTIME_DIR_DLLS
            "${NURCADE_SHERPA_ONNX_RUNTIME_DIR}/*.dll")
        list(APPEND NURCADE_SHERPA_ONNX_DLLS ${NURCADE_SHERPA_ONNX_RUNTIME_DIR_DLLS})
    endforeach()
    list(REMOVE_DUPLICATES NURCADE_SHERPA_ONNX_DLLS)
    if(NURCADE_SHERPA_ONNX_DLLS)
        add_custom_command(TARGET nuRCADEPlayer POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                ${NURCADE_SHERPA_ONNX_DLLS}
                "$<TARGET_FILE_DIR:nuRCADEPlayer>"
            VERBATIM)
    endif()
endif()
if(NURCADE_TTS_MODEL_DIR)
    add_custom_command(TARGET nuRCADEPlayer POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E rm -rf
            "$<TARGET_FILE_DIR:nuRCADEPlayer>/tts-model"
        COMMAND "${CMAKE_COMMAND}" -E make_directory
            "$<TARGET_FILE_DIR:nuRCADEPlayer>/tts-model"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${NURCADE_TTS_MODEL_DIR}"
            "$<TARGET_FILE_DIR:nuRCADEPlayer>/tts-model"
        VERBATIM)
endif()
foreach(NURCADE_VOICE_NAME IN LISTS NURCADE_MORE_VOICES)
    set(NURCADE_VOICE_DIR "${CMAKE_BINARY_DIR}/_deps/voices/vits-piper-${NURCADE_VOICE_NAME}-int8")
    set(NURCADE_VOICE_FILES
        "${NURCADE_VOICE_DIR}/${NURCADE_VOICE_NAME}.onnx"
        "${NURCADE_VOICE_DIR}/tokens.txt"
        "${NURCADE_VOICE_DIR}/MODEL_CARD")
    add_custom_command(TARGET nuRCADEPlayer POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory
            "$<TARGET_FILE_DIR:nuRCADEPlayer>/tts-model/${NURCADE_VOICE_NAME}"
        COMMAND "${CMAKE_COMMAND}" -E copy
            ${NURCADE_VOICE_FILES}
            "$<TARGET_FILE_DIR:nuRCADEPlayer>/tts-model/${NURCADE_VOICE_NAME}"
        VERBATIM)
    install(FILES ${NURCADE_VOICE_FILES}
        DESTINATION "tts-model/${NURCADE_VOICE_NAME}"
        COMPONENT engine)
endforeach()

if(MSVC)
    target_compile_options(nuRCADEEngine PRIVATE /W3 /utf-8)
    target_compile_options(nuRCADEWinSupport PRIVATE /W3)
    target_compile_options(nuRCADEPlayer PRIVATE /W3)
    target_link_options(nuRCADEPlayer PRIVATE /SUBSYSTEM:WINDOWS)
    set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY VS_STARTUP_PROJECT nuRCADEPlayer)
    set_property(GLOBAL PROPERTY USE_FOLDERS ON)
endif()

set_target_properties(nuRCADEEngine     PROPERTIES FOLDER "Engine")
set_target_properties(nuRCADEWinSupport PROPERTIES FOLDER "Engine")
set_target_properties(nuRCADEPlayer     PROPERTIES FOLDER "Engine")

source_group("Engine\\Source Files" FILES
    ${NURCADE_ENGINE_SOURCES})

source_group("Engine\\Header Files" FILES ${NURCADE_ENGINE_HEADERS})
source_group("WinSupport\\Source Files" FILES ${NURCADE_WIN_SUPPORT_SOURCES})
source_group("WinSupport\\Header Files" FILES ${NURCADE_WIN_SUPPORT_HEADERS})
source_group("Demo\\Source Files" FILES ${NURCADE_DEMO_SOURCES})
source_group("Demo\\Header Files" FILES ${NURCADE_DEMO_HEADERS})
source_group("Resource Files" FILES
    nuRCADE.rc
    nuRCADE-small.ico
    nuRCADE.ico
    ${NURCADE_RESOURCE_FILES})

add_custom_target(nuRCADEPackageResources
    DEPENDS ${NURCADE_RESOURCE_FILES})
set_target_properties(nuRCADEPackageResources PROPERTIES FOLDER "Packaging")

find_program(NURCADE_PWSH pwsh)
if(NURCADE_PWSH)
    set(NURCADE_COASTAL_DIR "${CMAKE_CURRENT_BINARY_DIR}/res/worlds/demo_embedded")
    # The buildings of the story, in order.
    set(NURCADE_STORY_WORLDS office annex research archives prison school hospital hangar)
    list(TRANSFORM NURCADE_STORY_WORLDS REPLACE "(.+)" "${NURCADE_COASTAL_DIR}/\\1.world.json")
    file(GLOB NURCADE_COASTAL_FIXTURES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/environment-props/*.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/environment-props/*.jpg"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/environment-props/*.png")
    add_custom_command(
        OUTPUT ${NURCADE_STORY_WORLDS} "${NURCADE_COASTAL_DIR}/demo.world.json"
        COMMAND "${NURCADE_PWSH}" -NoProfile -File
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/Update-CoastalDemoWorld.ps1"
            -OutputDirectory "${NURCADE_COASTAL_DIR}"
        DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/res/worlds/demo_embedded/demo.world.json"
            tests/Update-CoastalDemoWorld.ps1
            tests/New-DemoEnvironmentProps.ps1
            tests/New-DemoCourtyardRamp.ps1
            tests/Add-DemoUpperFloors.ps1
            tests/Add-DemoFloorPlan.ps1
            tests/Add-DemoStory.ps1
            ${NURCADE_COASTAL_FIXTURES}
        COMMENT "Generating the coastal demo world and rooftop intro"
        VERBATIM)
    # The translations change more often than the worlds, which take minutes to generate.
    add_custom_target(nuRCADECoastalDemo
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/res/worlds/demo_embedded/languages"
            "${NURCADE_COASTAL_DIR}/languages"
        DEPENDS ${NURCADE_STORY_WORLDS}
        VERBATIM)
    add_dependencies(nuRCADEPlayer nuRCADECoastalDemo)
    set_target_properties(nuRCADECoastalDemo PROPERTIES FOLDER "Packaging")
else()
    message(STATUS "PowerShell 7 (pwsh) was not found; the build will use the classic demo world")
endif()

###############################################################################
# Editor (.NET 8 WPF) — published as a self-contained Win-x64 app
###############################################################################

set(NURCADE_EDITOR_PROJECT
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor/NuRcade.Editor.csproj")
set(NURCADE_EDITOR_PUBLISH_DIR
    "${CMAKE_BINARY_DIR}/editor_publish")
set(NURCADE_EDITOR_PUBLISH_STAMP
    "${CMAKE_BINARY_DIR}/editor_publish.stamp")
set(NURCADE_EDITOR_EXE
    "${NURCADE_EDITOR_PUBLISH_DIR}/NuRcade.Editor.exe")

find_program(DOTNET_EXECUTABLE dotnet)
if(DOTNET_EXECUTABLE)
    file(GLOB NURCADE_EDITOR_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor/*.cs"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor/*.csproj"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor/*.xaml"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor.Core/*.cs"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor.Core/*.csproj"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor.Tests/*.cs"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor.Tests/*.csproj")

    add_custom_command(
        OUTPUT "${NURCADE_EDITOR_PUBLISH_STAMP}"
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${NURCADE_EDITOR_PUBLISH_DIR}"
        COMMAND "${DOTNET_EXECUTABLE}" publish "${NURCADE_EDITOR_PROJECT}"
            -c Release
            -r win-x64
            --self-contained true
            -p:DebugType=None
            -p:DebugSymbols=false
            -o "${NURCADE_EDITOR_PUBLISH_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E touch "${NURCADE_EDITOR_PUBLISH_STAMP}"
        DEPENDS ${NURCADE_EDITOR_SOURCES}
        COMMENT "Publishing nuRCADE Editor (self-contained Win-x64) for packaging"
        VERBATIM)

    add_custom_target(NuRcade.EditorPublish ALL
        DEPENDS "${NURCADE_EDITOR_PUBLISH_STAMP}")

    add_custom_target(NuRcade.EditorPublishFresh
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${NURCADE_EDITOR_PUBLISH_DIR}"
        COMMAND "${DOTNET_EXECUTABLE}" publish "${NURCADE_EDITOR_PROJECT}"
            -c Release
            -r win-x64
            --self-contained true
            -p:DebugType=None
            -p:DebugSymbols=false
            -o "${NURCADE_EDITOR_PUBLISH_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E touch "${NURCADE_EDITOR_PUBLISH_STAMP}"
        DEPENDS ${NURCADE_EDITOR_SOURCES}
        COMMENT "Fresh-publishing nuRCADE Editor for installer packaging"
        VERBATIM)

    add_dependencies(NuRcade.EditorPublishFresh NuRcade.EditorPublish)

    set_target_properties(NuRcade.EditorPublishFresh PROPERTIES
        FOLDER "Packaging"
        EXCLUDE_FROM_DEFAULT_BUILD TRUE)

    # Surface the editor C# projects inside the Visual Studio solution so the
    # whole workspace (engine + editor + installer) lives in nuRCADE.sln.
    if(CMAKE_GENERATOR MATCHES "Visual Studio")
        set(NURCADE_NETSDK_PROJECT_GUID
            "9A19103F-16F7-4668-BE54-9A1E7A4F7556")

        include_external_msproject(NuRcade.Editor.Core
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor.Core/NuRcade.Editor.Core.csproj"
            TYPE ${NURCADE_NETSDK_PROJECT_GUID}
            PLATFORM "Any CPU")

        include_external_msproject(NuRcade.Editor
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor/NuRcade.Editor.csproj"
            TYPE ${NURCADE_NETSDK_PROJECT_GUID}
            PLATFORM "Any CPU"
            NuRcade.Editor.Core)

        if(BUILD_TESTING)
            include_external_msproject(NuRcade.Editor.Tests
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor.Tests/NuRcade.Editor.Tests.csproj"
                TYPE ${NURCADE_NETSDK_PROJECT_GUID}
                PLATFORM "Any CPU"
                NuRcade.Editor.Core
                NuRcade.Editor)
        endif()

        set_target_properties(NuRcade.Editor.Core PROPERTIES
            FOLDER "Editor"
            EXCLUDE_FROM_ALL TRUE
            EXCLUDE_FROM_DEFAULT_BUILD TRUE)
        set_target_properties(NuRcade.Editor PROPERTIES
            FOLDER "Editor"
            EXCLUDE_FROM_ALL TRUE
            EXCLUDE_FROM_DEFAULT_BUILD TRUE)
        if(BUILD_TESTING)
            set_target_properties(NuRcade.Editor.Tests PROPERTIES
                FOLDER "Editor"
                EXCLUDE_FROM_ALL TRUE
                EXCLUDE_FROM_DEFAULT_BUILD TRUE)
        endif()
    endif()
else()
    message(WARNING "dotnet not found in PATH — editor will be skipped during packaging.")
    add_custom_target(NuRcade.EditorPublish
        COMMAND "${CMAKE_COMMAND}" -E echo
            "Skipping editor publish: dotnet not found. Install .NET 8 SDK to package the editor.")
endif()

###############################################################################
# Install rules — used by the standalone installer (CPack/NSIS)
###############################################################################

install(TARGETS nuRCADEPlayer
    RUNTIME DESTINATION .
    COMPONENT engine)

if(NURCADE_SHERPA_ONNX_DLLS)
    install(FILES ${NURCADE_SHERPA_ONNX_DLLS}
        DESTINATION .
        COMPONENT engine)
endif()
if(NURCADE_TTS_MODEL_DIR)
    install(DIRECTORY "${NURCADE_TTS_MODEL_DIR}/"
        DESTINATION tts-model
        COMPONENT engine)
endif()

# A PC without the Visual C++ runtime needs these files beside the player.
if(MSVC)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT engine)
    include(InstallRequiredSystemLibraries)
endif()

install(DIRECTORY res/
    DESTINATION res
    COMPONENT engine
    FILES_MATCHING
        PATTERN "*.json"
        PATTERN "*.md"
        PATTERN "*.bmp"
        PATTERN "*.jpg"
        PATTERN "*.png"
        PATTERN "*.mp3"
        PATTERN "*.ogg"
        PATTERN "*.oga"
        PATTERN "*.wav"
        PATTERN "*.wma"
        PATTERN "*.mid"
        PATTERN "*.midi"
        PATTERN "*.txt"
        REGEX " - backup[.]json$" EXCLUDE
        REGEX "/worlds/demo_embedded/((coastal|office|annex|research|archives|prison|school|hospital|hangar)[.]world[.]json|props)(/|$)" EXCLUDE)

if(NURCADE_PWSH)
    install(FILES ${NURCADE_STORY_WORLDS}
        DESTINATION res/worlds/demo_embedded
        COMPONENT engine)
    install(DIRECTORY "${NURCADE_COASTAL_DIR}/props/"
        DESTINATION res/worlds/demo_embedded/props
        COMPONENT engine)
endif()

install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/COPYING"
    DESTINATION .
    RENAME LICENSE.txt
    COMPONENT engine)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/THIRD-PARTY-NOTICES.md"
    DESTINATION .
    COMPONENT engine)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/packaging/licenses/"
    DESTINATION licenses
    COMPONENT engine)

if(DOTNET_EXECUTABLE)
    install(CODE "
        if(NOT EXISTS \"${NURCADE_EDITOR_EXE}\")
            message(FATAL_ERROR
                \"NuRcade.Editor.exe not found at ${NURCADE_EDITOR_EXE}. \"
                \"Build the NuRcade.EditorPublish target before running cpack.\")
        endif()
    " COMPONENT editor)

    install(DIRECTORY "${NURCADE_EDITOR_PUBLISH_DIR}/"
        DESTINATION editor
        COMPONENT editor
        USE_SOURCE_PERMISSIONS
        PATTERN "*.pdb" EXCLUDE)
endif()

###############################################################################
# CPack — NSIS installer
###############################################################################

set(CPACK_PACKAGE_NAME              "nuRCADE")
set(CPACK_PACKAGE_VENDOR            "Antonino Calderone")
set(CPACK_PACKAGE_CONTACT           "antonino.calderone@gmail.com")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "nuRCADE - New (nu) Raycasting Classic Arcade Development Engine")
set(CPACK_PACKAGE_VERSION           "${PROJECT_VERSION}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "nuRCADE")
set(CPACK_RESOURCE_FILE_LICENSE     "${CMAKE_CURRENT_SOURCE_DIR}/COPYING")
set(CPACK_PACKAGE_FILE_NAME
    "nuRCADE-${PROJECT_VERSION}-win-x64-setup")

if(NOT CPACK_GENERATOR)
    set(CPACK_GENERATOR "NSIS;ZIP")
endif()
set(CPACK_NSIS_DISPLAY_NAME         "nuRCADE ${PROJECT_VERSION}")
set(CPACK_NSIS_PACKAGE_NAME         "nuRCADE ${PROJECT_VERSION}")
set(CPACK_NSIS_HELP_LINK            "https://github.com/eantcal/nurcade")
set(CPACK_NSIS_URL_INFO_ABOUT       "https://github.com/eantcal/nurcade")
set(CPACK_NSIS_CONTACT              "${CPACK_PACKAGE_CONTACT}")
set(CPACK_NSIS_MODIFY_PATH          OFF)
set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
set(CPACK_NSIS_MUI_ICON
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor/Assets/AppIcon.ico")
set(CPACK_NSIS_MUI_UNIICON
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/NuRcade.Editor/src/NuRcade.Editor/Assets/AppIcon.ico")

set(CPACK_NSIS_MUI_FINISHPAGE_RUN "nuRCADEPlayer.exe")

set(CPACK_NSIS_CREATE_ICONS_EXTRA
    "CreateShortCut '$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\nuRCADE Player (demo world).lnk' '$INSTDIR\\\\nuRCADEPlayer.exe' '$\\\"$INSTDIR\\\\res\\\\worlds\\\\demo_embedded\\\\demo.world.json$\\\"' '$INSTDIR\\\\nuRCADEPlayer.exe' 0 SW_SHOWNORMAL '' 'Run the self-contained demo world'
    CreateShortCut '$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\nuRCADE Player.lnk' '$INSTDIR\\\\nuRCADEPlayer.exe' '' '$INSTDIR\\\\nuRCADEPlayer.exe' 0 SW_SHOWNORMAL '' 'Run the default nuRCADE world'
    CreateShortCut '$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\nuRCADE Editor.lnk' '$INSTDIR\\\\editor\\\\NuRcade.Editor.exe' '' '$INSTDIR\\\\editor\\\\NuRcade.Editor.exe' 0 SW_SHOWNORMAL '' 'Author worlds, blocks, and sprites for nuRCADE'")
set(CPACK_NSIS_DELETE_ICONS_EXTRA
    "Delete '$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\nuRCADE Player (demo world).lnk'
    Delete '$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\nuRCADE Player.lnk'
    Delete '$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\nuRCADE Editor.lnk'")

set(CPACK_COMPONENTS_ALL engine)
if(DOTNET_EXECUTABLE)
    list(APPEND CPACK_COMPONENTS_ALL editor)
endif()

set(CPACK_COMPONENT_ENGINE_DISPLAY_NAME "Engine and demo world")
set(CPACK_COMPONENT_ENGINE_DESCRIPTION
    "nuRCADE Player and self-contained world packages with maps, textures, and sprites.")
set(CPACK_COMPONENT_ENGINE_REQUIRED ON)

set(CPACK_COMPONENT_EDITOR_DISPLAY_NAME "nuRCADE Editor")
set(CPACK_COMPONENT_EDITOR_DESCRIPTION
    "Self-contained .NET 8 WPF authoring tool for maps, blocks, and sprites.")

include(CPack)

set(NURCADE_PACKAGE_DEPENDENCIES
    nuRCADEPlayer
    nuRCADEPackageResources)
if(DOTNET_EXECUTABLE)
    list(APPEND NURCADE_PACKAGE_DEPENDENCIES NuRcade.EditorPublishFresh)
endif()

foreach(NURCADE_CPACK_TARGET package PACKAGE)
    if(TARGET ${NURCADE_CPACK_TARGET})
        add_dependencies(
            ${NURCADE_CPACK_TARGET}
            ${NURCADE_PACKAGE_DEPENDENCIES})
    endif()
endforeach()

add_custom_target(nuRCADEFreshPackage
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${CMAKE_BINARY_DIR}/_CPack_Packages"
    COMMAND "${CMAKE_CPACK_COMMAND}"
        -C "$<CONFIG>"
        --config "${CMAKE_BINARY_DIR}/CPackConfig.cmake"
    DEPENDS ${NURCADE_PACKAGE_DEPENDENCIES} ${NURCADE_RESOURCE_FILES}
    COMMENT "Creating a fresh nuRCADE installer/package from rebuilt binaries and current resources"
    VERBATIM)

set_target_properties(nuRCADEFreshPackage PROPERTIES FOLDER "Packaging")

if(BUILD_TESTING)
    include(cmake/EngineTests.cmake)
    target_sources(nuRCADETests PRIVATE tests/PlayerCaptureTests.cpp tests/WinAudioTests.cpp)
    target_link_libraries(nuRCADETests PRIVATE nuRCADEWinSupport)

    # Driver-dependent OpenGL rendering probe. Run it explicitly to capture a PNG.
    add_executable(nuRCADEOpenGLPreview tests/OpenGLRoomPreview.cpp tests/OpaqueRoom.h)
    target_compile_definitions(nuRCADEOpenGLPreview PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(nuRCADEOpenGLPreview PRIVATE nuRCADEWinSupport)
    set_target_properties(nuRCADEOpenGLPreview PROPERTIES FOLDER "Engine/Tests")

    source_group("Tests" FILES
        tests/ActorSystemTests.cpp
        tests/ActorTacticsTests.cpp
        tests/CampaignMapTests.cpp
        tests/TitleScreenTests.cpp
        tests/ColumnDepthBufferTests.cpp
        tests/FrameBufferTests.cpp
        tests/MapCellTests.cpp
        tests/RayCasterTests.cpp
        tests/RaycastEngineSpriteTests.cpp
        tests/RenderRegressionTests.cpp
        tests/SceneLoaderTests.cpp
        tests/SpriteMetadataLoaderTests.cpp
        tests/SpriteSetTests.cpp
        tests/SpriteProjectionTests.cpp
        tests/SpriteTests.cpp
        tests/TextureTests.cpp
        tests/ViewWeaponTests.cpp
        tests/WorldJsonLoaderTests.cpp
        tests/WorldMeshBuilderTests.cpp
        tests/BenchmarkScene.h
        tests/RenderBenchmarkMain.cpp)
endif()
