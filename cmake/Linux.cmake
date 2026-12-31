# The Linux player. The engine and its tests build even without these packages.
find_package(SDL3 3.2 QUIET CONFIG)
find_package(OpenGL QUIET COMPONENTS OpenGL)
find_path(NURCADE_STB_INCLUDE_DIR NAMES stb_image_resize2.h PATH_SUFFIXES stb)

if(NOT SDL3_FOUND OR NOT TARGET OpenGL::OpenGL OR NOT NURCADE_STB_INCLUDE_DIR)
    message(WARNING
        "The player needs SDL 3, OpenGL and stb. On Ubuntu: "
        "sudo apt install libsdl3-dev libopengl-dev libgl-dev libstb-dev. "
        "Building only the engine and its tests.")
    return()
endif()

add_library(nuRCADESdlSupport STATIC
    src/render/OpenGLDaylight.h
    src/render/OpenGLRenderer.cpp
    src/render/OpenGLRenderer.h
    src/render/OpenGLSurface.h
    src/render/TextureLoader.h
    src/sdl/SdlAudio.cpp
    src/sdl/SdlAudio.h
    src/sdl/SdlHudCanvas.cpp
    src/sdl/SdlHologramTools.cpp
    src/sdl/SdlHudCanvas.h
    src/sdl/SdlSurface.cpp
    src/sdl/StbTextureLoader.cpp)
target_include_directories(nuRCADESdlSupport
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/render" "${CMAKE_CURRENT_SOURCE_DIR}/src/sdl"
    PRIVATE "${NURCADE_STB_INCLUDE_DIR}")
target_link_libraries(nuRCADESdlSupport PUBLIC nuRCADEEngine SDL3::SDL3 OpenGL::OpenGL)

add_executable(nuRCADEPlayer
    src/sdl/SdlPlayer.cpp
    src/sdl/Game.cpp
    src/sdl/Game.h
    src/sdl/PlayerWindow.cpp
    src/sdl/PlayerWindow.h
    src/sdl/SceneAssets.cpp
    src/sdl/SceneAssets.h
    src/app/SimulationClock.h
    src/app/VirtualClock.h)
target_include_directories(nuRCADEPlayer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/app")
target_link_libraries(nuRCADEPlayer PRIVATE nuRCADESdlSupport)
