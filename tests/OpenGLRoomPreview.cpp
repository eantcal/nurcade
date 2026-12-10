// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "ColorKeyRoom.h"
#include "FrameBuffer.h"
#include "OpaqueRoom.h"
#include "OpenGLRenderer.h"
#include "Player.h"
#include "RaycastEngine.h"
#include "RenderSceneView.h"
#include "WorldJsonLoader.h"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr int kWidth = 768;
constexpr int kHeight = 576;
constexpr double kTransparencyProjectionScale = 42'568.0;
constexpr double kOpaqueRoomProjectionScale = 36'864.0;

struct RoomMaterial {
    MapCell::TextureKey key;
    const char* name;
    const char* fileName;
    Color light;
    Color dark;
    Color joint;
    int tileWidth;
    int tileHeight;
    bool staggered;
};

const std::array<RoomMaterial, 4> kMaterials{{
    { 0x01, "wall", "wall.png", makeColor(174, 143, 111), makeColor(153, 124, 101), makeColor(94, 73, 62), 64, 32, true },
    { 0x02, "floor", "floor.png", makeColor(109, 119, 113), makeColor(74, 87, 84), makeColor(39, 49, 50), 32, 32, false },
    { 0x03, "ceiling", "ceiling.png", makeColor(195, 190, 173), makeColor(174, 172, 158), makeColor(108, 108, 101), 64, 64, false },
    { 0x04, "west face", "west_face.png", makeColor(63, 117, 119), makeColor(49, 99, 104), makeColor(28, 62, 68), 32, 64, false },
}};

Color windowsPixel(Color rgb)
{
    return makeColor(colorBlue(rgb), colorGreen(rgb), colorRed(rgb)) | 0xff000000u;
}

void installRoomTextures(WorldMap& map)
{
    constexpr int size = 128;
    for (const auto& material : kMaterials) {
        auto texture = std::make_shared<Texture>(size, size);
        for (int y = 0; y < size; ++y) {
            const auto row = y / material.tileHeight;
            const auto offset = material.staggered && row % 2 ? material.tileWidth / 2 : 0;
            for (int x = 0; x < size; ++x) {
                const auto shifted = x + offset;
                const auto column = shifted / material.tileWidth;
                const bool joint = shifted % material.tileWidth < 2 || y % material.tileHeight < 2;
                const auto tile = (row + column) % 2 ? material.dark : material.light;
                texture->setPixel(x, y, windowsPixel(joint ? material.joint : tile));
            }
        }
        map.applyTexture(material.key, std::move(texture));
    }
}

void verifyRoom(const FrameBuffer& frame)
{
    const auto pixelCount = static_cast<std::size_t>(frame.width()) * frame.height();
    for (const auto& material : kMaterials) {
        const auto expected = windowsPixel(material.light) & 0x00ffffffu;
        const auto count = std::count_if(frame.pixels(), frame.pixels() + pixelCount,
            [expected](Color value) { return (value & 0x00ffffffu) == expected; });
        if (count < 32) {
            throw std::runtime_error(std::string("Expected material is missing: ") + material.name);
        }
        std::cout << material.name << ": " << count << " verified pixels\n";
    }
}

void checkCom(HRESULT status, const char* message)
{
    if (FAILED(status)) {
        throw std::runtime_error(std::string(message) + " (HRESULT " + std::to_string(status) + ").");
    }
}

void writePng(
    const std::filesystem::path& output,
    std::uint32_t width,
    std::uint32_t height,
    const Color* pixels)
{
    using Microsoft::WRL::ComPtr;
    checkCom(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "Could not initialize COM");
    struct ComCleanup { ~ComCleanup() { CoUninitialize(); } } cleanup;

    ComPtr<IWICImagingFactory> factory;
    checkCom(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(factory.GetAddressOf())), "Could not create WIC factory");
    ComPtr<IWICStream> stream;
    checkCom(factory->CreateStream(stream.GetAddressOf()), "Could not create PNG stream");
    checkCom(stream->InitializeFromFilename(output.c_str(), GENERIC_WRITE), "Could not open PNG output");
    ComPtr<IWICBitmapEncoder> encoder;
    checkCom(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf()), "Could not create PNG encoder");
    checkCom(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Could not initialize PNG encoder");
    ComPtr<IWICBitmapFrameEncode> frame;
    checkCom(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr), "Could not create PNG frame");
    checkCom(frame->Initialize(nullptr), "Could not initialize PNG frame");
    checkCom(frame->SetSize(width, height), "Could not set PNG dimensions");
    auto format = GUID_WICPixelFormat24bppBGR;
    checkCom(frame->SetPixelFormat(&format), "Could not set PNG pixel format");
    if (format != GUID_WICPixelFormat24bppBGR) {
        throw std::runtime_error("WIC did not accept BGR pixels for the PNG.");
    }

    const auto pixelCount = static_cast<std::size_t>(width) * height;
    const auto* bgra = reinterpret_cast<const std::uint8_t*>(pixels);
    std::vector<std::uint8_t> bgr(pixelCount * 3);
    for (std::size_t i = 0; i < pixelCount; ++i) {
        std::copy_n(bgra + i * 4, 3, bgr.data() + i * 3);
    }
    checkCom(frame->WritePixels(height, width * 3, static_cast<UINT>(bgr.size()), bgr.data()), "Could not write PNG pixels");
    checkCom(frame->Commit(), "Could not commit PNG frame");
    checkCom(encoder->Commit(), "Could not commit PNG");
}

void exportRoom(const WorldMap& map, const std::filesystem::path& directory)
{
    if (!std::filesystem::create_directories(directory)) {
        throw std::runtime_error("The room export directory already exists.");
    }

    std::ofstream world(directory / "room.world.json", std::ios::binary);
    world << opaqueRoom::kWorld;
    world.close();
    if (!world) {
        throw std::runtime_error("Could not write the room JSON.");
    }
    for (const auto& material : kMaterials) {
        const auto* texture = map.getTexture(material.key);
        writePng(directory / material.fileName, texture->width(), texture->height(), texture->pixels());
    }
}

void expectPixel(const FrameBuffer& frame, int x, int y, Color expected, const char* description, int tolerance = 0)
{
    const auto actual = frame.pixel(x, y);
    if (std::abs(colorRed(actual) - colorRed(expected)) > tolerance
        || std::abs(colorGreen(actual) - colorGreen(expected)) > tolerance
        || std::abs(colorBlue(actual) - colorBlue(expected)) > tolerance) {
        throw std::runtime_error(std::string("Wrong color for ") + description
            + ": expected " + std::to_string(expected)
            + ", got " + std::to_string(actual & 0x00ffffffu));
    }
}

void verifyWallProjection()
{
    constexpr auto world = R"({
        "format": "nurcade.world",
        "version": 2,
        "grid": { "columns": 5, "rows": 5, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64 },
        "textures": { "01": { "file": "wall.png" } },
        "blocks": { "00": {}, "01": { "walls": [{ "texture": "01" }] } },
        "cells": [
            ["00", "00", "00", "00", "00"],
            ["00", "00", "00", "00", "00"],
            ["00", "00", "00", "01", "00"],
            ["00", "00", "00", "00", "00"],
            ["00", "00", "00", "00", "00"]
        ]
    })";
    WorldMap map;
    if (!WorldJsonLoader{}.loadFromString(world, map).success) {
        throw std::runtime_error("Could not load the wall projection test map.");
    }
    const Color wallColor = makeColor(51, 153, 223);
    auto wall = std::make_shared<Texture>(64, 64);
    std::fill_n(wall->pixels(), 64 * 64, wallColor);
    map.applyTexture(0x01, std::move(wall));
    auto sky = std::make_shared<Texture>(1, 1);
    sky->setPixel(0, 0, makeColor(20, 40, 60));
    map.applyTexture(MapCell::TRANSPARENT_TEXTURE_KEY, std::move(sky));

    constexpr double scale = 40'000.0;
    Player camera(96, 112, 60, kWidth, kHeight);
    camera.setAlpha(-camera.degHalfVisual());
    RaycastEngine software(scale);
    software.setDepthShadingLevel(1.0);
    OpenGLRenderer opengl(scale);
    const RenderSceneView scene{ camera, map };

    const auto isWall = [wallColor](Color pixel) { return (pixel & 0x00ffffffu) == wallColor; };
    for (const int slope : { 0, 29 }) {
        camera.setSlope(slope);
        software.renderToFrameBuffer(scene, kWidth, kHeight);
        const auto& expected = software.frameBuffer();
        const auto& actual = opengl.render(scene, kWidth, kHeight);
        const auto leftEdge = [&](const FrameBuffer& frame) {
            const auto* row = frame.pixels() + (kHeight / 2) * kWidth;
            return std::find_if(row, row + kWidth, isWall) - row;
        };
        const auto topEdge = [&](const FrameBuffer& frame) {
            constexpr int x = 4 * kWidth / 5;
            for (int y = 0; y < kHeight; ++y) {
                if (isWall(frame.pixel(x, y))) {
                    return y;
                }
            }
            return kHeight;
        };
        if (leftEdge(expected) == kWidth || std::abs(leftEdge(actual) - leftEdge(expected)) > 2
            || topEdge(expected) == kHeight || std::abs(topEdge(actual) - topEdge(expected)) > 2) {
            throw std::runtime_error("OpenGL wall edges differ from the software projection.");
        }
    }
    std::cout << "Verified horizontal and vertical wall edges against the software renderer.\n";
}

void verifyPanorama(OpenGLRenderer& renderer)
{
    const std::array<Cell, 9> cells{};
    WorldMap map;
    if (!map.setCells(cells.data(), 3, 3)) {
        throw std::runtime_error("Could not create the open panorama test map.");
    }
    map.resizeCell(64, 64);
    Player camera(96, 96, 60, 80, 50);
    RaycastEngine software(500000);
    constexpr int width = 173;
    constexpr int height = 72;
    const RenderSceneView scene{ camera, map };

    // Exercise both the texture-width and projection-width limits on horizontal wrapping.
    for (const int textureWidth : { 37, 128 }) {
        auto sky = std::make_shared<Texture>(textureWidth, 23);
        for (std::uint32_t y = 0; y < sky->height(); ++y) {
            for (std::uint32_t x = 0; x < sky->width(); ++x) {
                sky->setPixel(x, y, makeColor(2 * x, 7 * y, x + y));
            }
        }
        map.applyTexture(MapCell::TRANSPARENT_TEXTURE_KEY, std::move(sky));
        renderer.invalidateWorld();

        for (const int alpha : { 0, -17 }) {
            camera.setAlpha(alpha);
            software.renderToFrameBuffer(scene, width, height);
            const auto& actual = renderer.render(scene, width, height);
            const auto& expected = software.frameBuffer();
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    expectPixel(actual, x, y, expected.pixel(x, y), "panorama sampling");
                }
            }
        }
    }
    std::cout << "Verified panorama pixels against the software renderer.\n";
}

Color blendColor(Color source, Color background, int alpha)
{
    const auto channel = [alpha](int src, int dst) {
        return (src * alpha + dst * (255 - alpha) + 127) / 255;
    };
    return makeColor(channel(colorRed(source), colorRed(background)),
        channel(colorGreen(source), colorGreen(background)),
        channel(colorBlue(source), colorBlue(background)));
}

constexpr int kCenter = kWidth / 2;
constexpr int kOpening = kHeight / 2 - kHeight / 9;
constexpr int kPanel = kHeight / 2 + kHeight / 9;
constexpr int kSpriteBorder = kCenter - kWidth / 6;
constexpr int kSideOpening = kWidth / 32;

void loadTransparencyRoom(WorldMap& map)
{
    const auto loaded = WorldJsonLoader{}.loadFromString(colorKeyRoom::kWorld, map);
    if (!loaded.success) {
        throw std::runtime_error(loaded.errors.empty() ? "Could not load the transparency room." : loaded.errors.front());
    }
}

void renderCutoutRoom(const std::filesystem::path& output)
{
    WorldMap map;
    loadTransparencyRoom(map);
    colorKeyRoom::installTextures(map);
    const auto camera = colorKeyRoom::makeCamera(kWidth, kHeight);
    const std::array sprites{ colorKeyRoom::makeSprite() };

    OpenGLRenderer renderer(kTransparencyProjectionScale);
    std::cout << "OpenGL " << renderer.driverDescription() << '\n';
    const auto& emptyRoom = renderer.render({ camera, map }, kWidth, kHeight);
    expectPixel(emptyRoom, kCenter, kOpening, colorKeyRoom::kWallColor, "wall through the hole");
    expectPixel(emptyRoom, kCenter, kPanel, colorKeyRoom::kPanelColor, "opaque panel without sprite");

    const auto& populatedRoom = renderer.render({ camera, map, sprites }, kWidth, kHeight);
    expectPixel(populatedRoom, kCenter, kOpening, colorKeyRoom::kSpriteColor, "sprite through the hole");
    expectPixel(populatedRoom, kCenter, kPanel, colorKeyRoom::kPanelColor, "panel in front of sprite");
    expectPixel(populatedRoom, kSpriteBorder, kOpening, colorKeyRoom::kWallColor, "sprite color-key border");
    writePng(output, populatedRoom.width(), populatedRoom.height(), populatedRoom.pixels());
    std::cout << "Verified wall and sprite color keys and sprite occlusion. Wrote " << output.string() << '\n';
}

void renderGlassRoom(const std::filesystem::path& output)
{
    using namespace colorKeyRoom;
    // Allow one byte of rounding per blend when reading back the GPU's color buffer.
    constexpr int tolerance = 1;
    WorldMap map;
    loadTransparencyRoom(map);
    installTextures(map, Panel::Glass, SpriteTexture::Translucent);
    const auto camera = makeCamera(kWidth, kHeight);
    std::array sprites{ makeSprite() };
    OpenGLRenderer renderer(kTransparencyProjectionScale);
    std::cout << "OpenGL " << renderer.driverDescription() << '\n';

    const auto& emptyRoom = renderer.render({ camera, map }, kWidth, kHeight);
    expectPixel(emptyRoom, kCenter, kOpening, blendColor(kGlassColor, kWallColor, kHalfAlpha),
        "glass blending with the back wall", tolerance);
    const auto clearColor = makeColor(26, 20, 15);
    expectPixel(emptyRoom, kCenter, kOpening / 2, blendColor(kGlassColor, clearColor, kHalfAlpha),
        "glass blending with the clear background", tolerance);
    expectPixel(emptyRoom, kSideOpening, kOpening, kWallColor, "back wall through alpha-zero opening");
    const auto& layered = renderer.render({ camera, map, sprites }, kWidth, kHeight);
    const auto overWall = blendColor(kSpriteColor, kWallColor, kHalfAlpha);
    expectPixel(layered, kCenter, kOpening, blendColor(kGlassColor, overWall, kHalfAlpha),
        "back-to-front glass and translucent sprite", 2 * tolerance);

    installTextures(map, Panel::Glass);
    renderer.invalidateWorld();

    sprites.front().x = 112.0;
    const auto& foreground = renderer.render({ camera, map, sprites }, kWidth, kHeight);
    expectPixel(foreground, kCenter, kOpening, kSpriteColor, "opaque sprite in front of the glass");

    sprites.front() = makeSprite();
    const auto& populatedRoom = renderer.render({ camera, map, sprites }, kWidth, kHeight);
    expectPixel(populatedRoom, kCenter, kOpening, blendColor(kGlassColor, kSpriteColor, kHalfAlpha),
        "glass blending with the sprite behind it", tolerance);
    expectPixel(populatedRoom, kCenter, kPanel, kPanelColor, "opaque panel occluding the sprite");
    writePng(output, populatedRoom.width(), populatedRoom.height(), populatedRoom.pixels());
    std::cout << "Verified alpha cutout, wall and sprite blending, and occlusion. Wrote " << output.string() << '\n';
}

} // namespace

int wmain(int argc, wchar_t* argv[])
{
    try {
        if (argc == 3 && std::wstring_view(argv[1]) == L"--cutout") {
            renderCutoutRoom(argv[2]);
            return 0;
        }
        if (argc == 3 && std::wstring_view(argv[1]) == L"--glass") {
            renderGlassRoom(argv[2]);
            return 0;
        }
        WorldMap map;
        const auto loaded = WorldJsonLoader{}.loadFromString(opaqueRoom::kWorld, map);
        if (!loaded.success || !map.hasPlayerStart()) {
            throw std::runtime_error(loaded.errors.empty() ? "Could not load the room camera." : loaded.errors.front());
        }
        installRoomTextures(map);

        if (argc == 3 && std::wstring_view(argv[1]) == L"--export-room") {
            exportRoom(map, argv[2]);
            return 0;
        }
        if (argc > 2 || (argc == 2 && std::wstring_view(argv[1]).starts_with(L"--"))) {
            throw std::invalid_argument("Usage: nuRCADEOpenGLPreview "
                "[output.png | --cutout output.png | --glass output.png | --export-room directory]");
        }

        verifyWallProjection();
        OpenGLRenderer renderer(kOpaqueRoomProjectionScale);
        std::cout << "OpenGL " << renderer.driverDescription() << '\n';
        Player camera(0, 0, 90, kWidth, kHeight);
        const auto [column, row] = map.getPlayerCellPos();
        camera.setPos({ column * map.getCellDx(), row * map.getCellDy() });
        const auto yaw = std::lround(map.getPlayerFacingDegrees() * camera.deg360() / 360.0);
        camera.setAlpha(static_cast<int>(yaw) - camera.degHalfVisual());

        const RenderSceneView view{ camera, map };
        const auto& frame = renderer.render(view, kWidth, kHeight);
        verifyRoom(frame);

        const std::filesystem::path output = argc > 1 ? argv[1] : L"nurcade-opengl-room.png";
        writePng(output, frame.width(), frame.height(), frame.pixels());
        std::cout << "Rendered the room to " << output.string() << '\n';
        verifyPanorama(renderer);
        return 0;
    }
    catch (const std::exception& error) {
        std::cerr << "nuRCADE OpenGL preview: " << error.what() << '\n';
        return 1;
    }
}
