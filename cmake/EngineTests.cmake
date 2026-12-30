# Platform-neutral engine tests and the software rendering benchmark.
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(INSTALL_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(googletest)

add_executable(nuRCADETests
    tests/ActorSystemTests.cpp
    tests/ActorTacticsTests.cpp
    tests/ArsenalTests.cpp
    tests/CampaignMapTests.cpp
    tests/CheckpointTests.cpp
    tests/ColumnDepthBufferTests.cpp
    tests/CombatTests.cpp
    tests/CompanionTests.cpp
    tests/FrameBufferTests.cpp
    tests/HudTests.cpp
    tests/InstrumentsTests.cpp
    tests/LanguageTests.cpp
    tests/MenuBarTests.cpp
    tests/LiftTests.cpp
    tests/MapCellTests.cpp
    tests/MissionTests.cpp
    tests/PauseMenuTests.cpp
    tests/PickupTests.cpp
    tests/RayCasterTests.cpp
    tests/RaycastEngineSpriteTests.cpp
    tests/RenderRegressionTests.cpp
    tests/SavedGameTests.cpp
    tests/SceneLoaderTests.cpp
    tests/SpriteMetadataLoaderTests.cpp
    tests/SpriteSetTests.cpp
    tests/SpriteProjectionTests.cpp
    tests/SpriteTests.cpp
    tests/StoryTests.cpp
    tests/TextureTests.cpp
    tests/TitleScreenTests.cpp
    tests/ViewWeaponTests.cpp
    tests/VirtualClockTests.cpp
    tests/WorldJsonLoaderTests.cpp
    tests/WorldMeshBuilderTests.cpp
    tests/BenchmarkScene.h)

if(TARGET nuRCADECoastalDemo)
    add_dependencies(nuRCADETests nuRCADECoastalDemo)
    target_compile_definitions(nuRCADETests PRIVATE NURCADE_STORY_DIR="${NURCADE_COASTAL_DIR}")
endif()
target_include_directories(nuRCADETests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/render"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/app")

target_compile_definitions(nuRCADETests PRIVATE
    NURCADE_REPO_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

target_link_libraries(nuRCADETests PRIVATE
    nuRCADEEngine
    GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(nuRCADETests
    DISCOVERY_MODE PRE_TEST)

set_target_properties(nuRCADETests PROPERTIES FOLDER "Engine/Tests")

# Offscreen rendering benchmark (standalone console app, not a ctest).
add_executable(nuRCADEBenchmark
    tests/RenderBenchmarkMain.cpp
    tests/BenchmarkScene.h)

target_include_directories(nuRCADEBenchmark PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine")

target_link_libraries(nuRCADEBenchmark PRIVATE nuRCADEEngine)
set_target_properties(nuRCADEBenchmark PROPERTIES FOLDER "Engine/Tests")
