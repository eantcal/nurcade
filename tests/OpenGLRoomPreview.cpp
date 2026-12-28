// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "ColorKeyRoom.h"
#include "FrameBuffer.h"
#include "OpaqueRoom.h"
#include "OpenGLRenderer.h"
#include "Player.h"
#include "RaycastEngine.h"
#include "RenderSceneView.h"
#include "ViewWeapon.h"
#include "WinTextureLoader.h"
#include "WorldJsonLoader.h"

#include <nlohmann/json.hpp>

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
#include <limits>
#include <memory>
#include <numbers>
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

void verifySolidDiagonalWall()
{
    constexpr auto world = R"({
        "format": "nurcade.world",
        "version": 3,
        "grid": {"columns": 3, "rows": 3, "cellWidth": 128, "cellDepth": 128, "defaultWallHeight": 128},
        "textures": {"01": {"file": "diagonal.png"}},
        "blocks": {
            "00": {},
            "01": {"wallSegments": [
                {"from": [0.125, 0.125], "to": [0.875, 0.875], "bottom": 0, "top": 128,
                 "texture": "01", "collision": true}
            ]}
        },
        "cells": [["00", "00", "00"], ["00", "01", "00"], ["00", "00", "00"]]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    if (!loaded.success) {
        throw std::runtime_error(loaded.errors.front());
    }

    const auto color = makeColor(52, 169, 223);
    auto texture = std::make_shared<Texture>(1, 1);
    texture->setPixel(0, 0, color);
    map.applyTexture(0x01, std::move(texture));

    OpenGLRenderer renderer(kOpaqueRoomProjectionScale);
    Player camera(0, 0, 60, kWidth, kHeight);
    const std::array<WorldMap::Point2d, 2> views{{ { 80, 192 }, { 304, 192 } }};
    for (std::size_t side = 0; side < views.size(); ++side) {
        const auto origin = views[side];
        const auto target = views[1 - side];
        camera.setPos(origin);
        camera.setAlpha((side == 0 ? 0 : camera.deg180()) - camera.degHalfVisual());
        const auto& frame = renderer.render({ camera, map }, kWidth, kHeight);
        expectPixel(frame, kWidth / 2, kHeight / 2, color, "solid diagonal wall from either side");
        camera.moveTo(static_cast<int>(std::abs(target.first - origin.first)), map, 0);
        if (camera.getPosition() != origin || !map.solidWallSegmentBlocks(origin, target)) {
            throw std::runtime_error("Solid diagonal did not block movement and sight from both sides.");
        }
        for (int step = 0; step < 32; ++step) {
            camera.moveTo(8, map, 0);
        }
        const auto [stoppedX, stoppedY] = camera.getPosition();
        const auto direction = side == 0 ? 1.0 : -1.0;
        if (direction * (stoppedX - origin.first) <= 0.0
            || direction * (stoppedX - 192.0) >= 0.0
            || !map.solidWallSegmentBlocks({ stoppedX, stoppedY }, target)
            || map.solidWallSegmentBlocks({ origin.first, 80 }, { target.first, 80 })) {
            throw std::runtime_error("The approach must stop at the diagonal and leave sight clear around its end.");
        }
    }
    std::cout << "Verified OpenGL rendering, movement and sight on both sides of the solid diagonal.\n";
}

void verifyRamp()
{
    constexpr auto world = R"({
        "format": "nurcade.world",
        "version": 3,
        "grid": {"columns": 5, "rows": 3, "cellWidth": 128, "cellDepth": 128, "defaultWallHeight": 128},
        "textures": {"01": {"file": "floor.png"}, "02": {"file": "ramp.png"}, "03": {"file": "strip.png"}},
        "blocks": {
            "00": {"floor": {"texture": "01", "height": 0}},
            "01": {"floor": {"texture": "02", "height": 0}, "ramp": {"uphill": "east", "rise": 32}},
            "02": {"floor": {"texture": "01", "height": 32}},
            "03": {"floor": {"texture": "01", "height": 32},
                   "walls": [{"texture": "03", "bottom": 92, "top": 100, "collision": false}]}
        },
        "cells": [["00", "00", "00", "00", "00"], ["00", "00", "01", "02", "03"], ["00", "00", "00", "00", "00"]]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    if (!loaded.success) {
        throw std::runtime_error(loaded.errors.front());
    }

    const auto floorColor = makeColor(77, 89, 84);
    const auto rampColor = makeColor(49, 171, 126);
    const auto stripColor = makeColor(205, 126, 40);
    const auto actorColor = makeColor(205, 60, 211);
    const std::array colors{ floorColor, rampColor, stripColor, actorColor };
    for (std::size_t i = 0; i < colors.size(); ++i) {
        auto texture = std::make_shared<Texture>(1, 1);
        texture->setPixel(0, 0, colors[i]);
        map.applyTexture(static_cast<MapCell::TextureKey>(i + 1), std::move(texture));
    }

    OpenGLRenderer renderer(kOpaqueRoomProjectionScale);
    Player camera(192, 192, 60, kWidth, kHeight, 0, 0.5);
    camera.setAlpha(-camera.degHalfVisual());
    const std::array<double, 5> heights{ 0.0, 16.0, 32.0, 16.0, 0.0 };
    const std::array<double, 5> positions{ 192.0, 320.0, 448.0, 320.0, 192.0 };
    for (std::size_t stop = 0; stop < positions.size(); ++stop) {
        if (stop != 0) {
            for (int step = 0; step < 16; ++step) {
                camera.moveTo(stop <= 2 ? 8 : -8, map, 0);
            }
        }
        const auto [x, y] = camera.getPosition();
        if (std::abs(x - positions[stop]) > 0.01 || std::abs(y - 192.0) > 0.01
            || std::abs(map.groundHeightAt(x, y) - heights[stop]) > 0.01) {
            throw std::runtime_error("Player did not traverse the ramp and landings at the expected heights.");
        }
        const auto& frame = renderer.render({ camera, map }, kWidth, kHeight);
        const auto atStrip = (frame.pixel(kWidth / 2, kHeight / 2) & 0x00ffffffu) == stripColor;
        if (atStrip != (stop == 2)) {
            throw std::runtime_error("OpenGL camera did not rise to the height marker only on the high landing.");
        }
        if (stop == 0) {
            const auto pixels = static_cast<std::size_t>(frame.width()) * frame.height();
            const auto hit = std::find_if(frame.pixels(), frame.pixels() + pixels, [rampColor](Color pixel) {
                return (pixel & 0x00ffffffu) == rampColor;
            });
            if (hit == frame.pixels() + pixels) {
                throw std::runtime_error("OpenGL did not draw the textured ramp.");
            }
        }
    }

    const WorldMap::Point2d side{ 352, 80 }; // Near the top. The low half can be climbed from the side.
    camera.setPos(side);
    camera.setAlpha(camera.deg90() - camera.degHalfVisual());
    camera.moveTo(100, map, 0);
    if (camera.getPosition() != side) {
        throw std::runtime_error("Player was able to enter the ramp across a vertical side.");
    }
    // From halfway up the ramp, the actor stands on top of the elevated landing.
    // Its ungrounded billboard would fit entirely underneath the landing.
    camera.setPos({ 320, 192 });
    camera.setAlpha(-camera.degHalfVisual());
    std::array<Sprite, 1> actors;
    auto& actor = actors.front();
    actor.x = 448;
    actor.y = 192;
    actor.scale = 30;
    actor.followsGround = true;
    actor.frames = DirectionalSpriteFrames({ { 4 } });
    const auto& frame = renderer.render({ camera, map, actors }, kWidth, kHeight);
    const auto pixels = static_cast<std::size_t>(frame.width()) * frame.height();
    const auto hasActor = std::any_of(frame.pixels(), frame.pixels() + pixels, [actorColor](Color pixel) {
        return (pixel & 0x00ffffffu) == actorColor;
    });
    if (!hasActor) {
        throw std::runtime_error("OpenGL did not place the grounded actor above the raised landing.");
    }

    std::cout << "Traversed OpenGL ramp in both directions: ground heights 0, 16, 32, 16, 0.\n";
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

void verifySphericalPanorama()
{
    const std::array<Cell, 9> cells{};
    WorldMap map;
    if (!map.setCells(cells.data(), 3, 3)) {
        throw std::runtime_error("Could not create the spherical panorama test map.");
    }
    map.resizeCell(64, 64);
    map.setPanorama360(true);
    Player camera(96, 96, 60, 80, 50);
    const std::array<Color, 4> cardinal{
        makeColor(230, 60, 50), makeColor(56, 200, 80),
        makeColor(38, 90, 214), makeColor(250, 190, 62)
    };
    auto sky = std::make_shared<Texture>(16, 8);
    for (unsigned y = 0; y < sky->height(); ++y) {
        for (unsigned x = 0; x < sky->width(); ++x) {
            sky->setPixel(x, y, cardinal[((x + 2) / 4) % cardinal.size()]);
        }
    }
    map.applyTexture(MapCell::TRANSPARENT_TEXTURE_KEY, std::move(sky));

    OpenGLRenderer gl(1600);
    for (const auto projection : { OpenGLProjection::Legacy, OpenGLProjection::Panoramic }) {
        for (unsigned direction = 0; direction < cardinal.size(); ++direction) {
            camera.setAlpha(static_cast<int>(direction) * camera.deg90() - camera.degHalfVisual());
            const auto& frame = gl.render({ camera, map }, 80, 50, {}, projection);
            expectPixel(frame, 40, 25, cardinal[direction], "heading in the 360-degree panorama");
        }
    }
    std::cout << "Verified all four panorama headings, including the wrap at zero degrees.\n";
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
            const auto& actual = renderer.render(scene, width, height, { 0.8, 200.0 });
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

void loadSinglePanelRoom(WorldMap& map)
{
    const auto loaded = WorldJsonLoader{}.loadFromString(colorKeyRoom::kWorld, map);
    if (!loaded.success) {
        throw std::runtime_error(loaded.errors.empty() ? "Could not load the transparency room." : loaded.errors.front());
    }
    // These previews use a single sheet. The layered room exercises both sides of full cells.
    constexpr int row = 1;
    constexpr int column = 2;
    auto panel = *map.blockAtCell(row, column);
    auto& faces = panel.walls.front().facesEnabled;
    faces.fill(false);
    faces[static_cast<std::size_t>(nu::rcade::WallFace::West)] = true;
    map.setBlockDefinition(map.blockIdAt(row, column), std::move(panel));
}

void renderCutoutRoom(const std::filesystem::path& output)
{
    WorldMap map;
    loadSinglePanelRoom(map);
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
    loadSinglePanelRoom(map);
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

void verifyDoorFrames()
{
    using namespace colorKeyRoom;
    constexpr int row = 1;
    constexpr int column = 2;
    constexpr double openTime = 0.5;
    constexpr int openingProbeX = kCenter + kWidth / 6;
    constexpr int probeY = kHeight / 2;

    WorldMap map;
    loadSinglePanelRoom(map);
    installTextures(map);
    auto block = *map.blockAtCell(row, column);
    block.door.enabled = true;
    block.door.triggerDistanceCells = 2.0;
    block.door.openTimeSeconds = openTime;
    block.door.animationTextureKeys = { 0x02, 0x03, 0x04 };
    map.setBlockDefinition(map.blockIdAt(row, column), std::move(block));

    const auto installFrame = [&](MapCell::TextureKey key, std::uint32_t coveredColumns) {
        auto frame = std::make_shared<Texture>(64, 64);
        frame->setHasAlpha(true);
        for (std::uint32_t y = 0; y < frame->height(); ++y) {
            std::fill_n(frame->pixels() + y * frame->width(), coveredColumns, withAlpha(kPanelColor, 255));
        }
        map.applyTexture(key, std::move(frame));
    };
    installFrame(0x02, 64);
    installFrame(0x03, 36);
    installFrame(0x04, 0);

    const auto camera = makeCamera(kWidth, kHeight);
    const RenderSceneView view{ camera, map };
    OpenGLRenderer opengl(kTransparencyProjectionScale);
    RaycastEngine software(kTransparencyProjectionScale);
    software.setDepthShadingLevel(1.0);

    const auto verify = [&](Color center, Color adjacent, const char* phase) {
        const auto& frame = opengl.render(view, kWidth, kHeight);
        software.renderToFrameBuffer(view, kWidth, kHeight);
        expectPixel(frame, kCenter, probeY, center, phase);
        expectPixel(frame, openingProbeX, probeY, adjacent, phase);
        expectPixel(software.frameBuffer(), kCenter, probeY, center, phase);
        expectPixel(software.frameBuffer(), openingProbeX, probeY, adjacent, phase);
    };

    verify(kPanelColor, kPanelColor, "closed door");
    map.updateDoors(camera.getX(), camera.getY(), {}, openTime / 2.0);
    verify(kPanelColor, kWallColor, "half-open door");
    map.updateDoors(camera.getX(), camera.getY(), {}, openTime / 2.0);
    verify(kWallColor, kWallColor, "open door");
    map.forceDoorClosingAt(row, column, openTime / 2.0);
    verify(kPanelColor, kPanelColor, "closed door after reopening");

    auto doorWithBackFace = *map.blockAtCell(row, column);
    auto& span = doorWithBackFace.walls.front();
    span.facesEnabled[static_cast<std::size_t>(nu::rcade::WallFace::East)] = true;
    span.interiorTextureKey = 0x02;
    map.setBlockDefinition(map.blockIdAt(row, column), std::move(doorWithBackFace));
    constexpr int backdropColumn = 4;
    map.setBlockId(row, column + 1, map.blockIdAt(row, backdropColumn));
    map.set(row, column + 1, map[row][backdropColumn]);
    map.forceDoorOpenAt(row, column);
    opengl.invalidateWorld();
    verify(kWallColor, kWallColor, "solid wall sharing the open door's rear plane");

    std::cout << "Verified door animation and occlusion in both renderers.\n";
}

void verifyLockedDoorOverlay()
{
    using namespace colorKeyRoom;
    constexpr int row = 1;
    constexpr int column = 2;
    constexpr int hole = kCenter + kWidth / 6;
    constexpr int unpainted = kCenter - kWidth / 6;
    constexpr int y = kHeight / 2;
    constexpr int alpha = 128;
    const Color lockColor = makeColor(237, 61, 190);

    WorldMap map;
    loadSinglePanelRoom(map);
    installTextures(map);
    auto block = *map.blockAtCell(row, column);
    block.door.enabled = true;
    block.door.requiredKey = "green";
    block.door.lockedOverlayTextureKeysByKey.emplace("green", 0x03);
    map.setBlockDefinition(map.blockIdAt(row, column), std::move(block));

    auto panel = std::make_shared<Texture>(64, 64);
    auto overlay = std::make_shared<Texture>(64, 64);
    overlay->setHasAlpha(true);
    for (std::uint32_t row = 0; row < panel->height(); ++row) {
        for (std::uint32_t x = 0; x < panel->width(); ++x) {
            panel->setPixel(x, row, x < 36 ? kPanelColor : 0);
            if (x >= 30 && x < 42) {
                overlay->setPixel(x, row, withAlpha(lockColor, alpha));
            }
        }
    }
    map.applyTexture(0x02, std::move(panel));
    map.applyTexture(0x03, std::move(overlay));

    const auto camera = makeCamera(kWidth, kHeight);
    const RenderSceneView view{ camera, map };
    OpenGLRenderer opengl(kTransparencyProjectionScale);
    RaycastEngine software(kTransparencyProjectionScale);
    software.setDepthShadingLevel(1.0);
    const auto verify = [&](Color center, Color opening) {
        const auto& frame = opengl.render(view, kWidth, kHeight);
        software.renderToFrameBuffer(view, kWidth, kHeight);
        for (const auto* result : { &frame, &software.frameBuffer() }) {
            expectPixel(*result, kCenter, y, center, "overlay on the door panel", 1);
            expectPixel(*result, hole, y, opening, "overlay across the door's color-key opening", 1);
            expectPixel(*result, unpainted, y, kPanelColor, "door texel under a transparent overlay texel");
        }
    };
    const auto lockedPanel = blendColor(lockColor, kPanelColor, alpha);
    const auto lockedHole = blendColor(lockColor, kWallColor, alpha);

    verify(lockedPanel, lockedHole);
    map.setDoorKeyring({ "red" });
    verify(lockedPanel, lockedHole);
    map.setDoorKeyring({ "green" });
    verify(kPanelColor, kWallColor);
    map.setDoorKeyring({});
    verify(lockedPanel, lockedHole);
    std::cout << "Verified locked door overlays and keyring changes in both renderers.\n";
}

void verifyAnimatedWallOverlay()
{
    using namespace colorKeyRoom;
    constexpr auto world = R"({
        "format": "nurcade.world",
        "version": 2,
        "grid": {"columns": 3, "rows": 3, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
        "textures": {
            "01": {"file": "wall.png"}, "02": {"file": "wall2.png"},
            "03": {"file": "monitor.png"}, "04": {"file": "monitor2.png"}
        },
        "blocks": {
            "00": {},
            "01": {
                "walls": [{"kind": "solid", "texture": "01", "bottom": 0, "top": 64}],
                "animations": [
                    {"target": "wall", "wallIndex": 0, "face": "west", "frameDurationMs": 2500,
                     "frames": ["01", "02"]},
                    {"target": "wallOverlay", "wallIndex": 0, "face": "all", "frameDurationMs": 2500,
                     "frames": ["03", "04"]}
                ]
            }
        },
        "cells": [["00", "00", "00"], ["00", "00", "01"], ["00", "00", "00"]]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    if (!loaded.success) {
        throw std::runtime_error(loaded.errors.front());
    }

    const std::array baseColors{ kWallColor, kPanelColor };
    const std::array overlayColors{ kSpriteColor, kGlassColor };
    for (std::size_t i = 0; i < baseColors.size(); ++i) {
        auto base = std::make_shared<Texture>(64, 64);
        std::fill_n(base->pixels(), 64 * 64, baseColors[i]);
        map.applyTexture(static_cast<MapCell::TextureKey>(i + 1), std::move(base));

        auto overlay = std::make_shared<Texture>(64, 64);
        overlay->setHasAlpha(true);
        for (int y = 0; y < 64; ++y) {
            for (int x = 16; x < 48; ++x) {
                overlay->setPixel(x, y, withAlpha(overlayColors[i], 255));
            }
        }
        map.applyTexture(static_cast<MapCell::TextureKey>(i + 3), std::move(overlay));
    }

    auto camera = makeCamera(kWidth, kHeight);
    camera.setPos({ 64, 96 });
    const RenderSceneView view{ camera, map };
    OpenGLRenderer opengl(kTransparencyProjectionScale);
    RaycastEngine software(kTransparencyProjectionScale);
    software.setDepthShadingLevel(1.0);
    for (const std::size_t phase : { 0u, 1u, 0u }) {
        software.renderToFrameBuffer(view, kWidth, kHeight);
        const auto& frame = opengl.render(view, kWidth, kHeight);
        for (const auto* result : { &software.frameBuffer(), &frame }) {
            expectPixel(*result, kWidth / 2, kHeight / 2, overlayColors[phase], "non-door monitor overlay");
            expectPixel(*result, kWidth / 2 + kWidth / 3, kHeight / 2, baseColors[phase],
                "animated wall showing through the monitor's transparent border");
        }
        map.advanceDynamicTextures(2.5);
    }
    std::cout << "Verified looping wall and monitor animations in both renderers.\n";
}

void verifyDistanceShading()
{
    constexpr auto world = R"({
        "format": "nurcade.world",
        "version": 2,
        "grid": { "columns": 9, "rows": 7, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64 },
        "textures": { "01": { "file": "wall.png" }, "02": { "file": "surface.png" } },
        "blocks": {
            "00": { "floor": { "texture": "02" }, "ceiling": { "texture": "02", "height": 64 } },
            "01": { "walls": [{ "texture": "01" }] }
        },
        "cells": [
            ["01", "01", "01", "01", "01", "01", "01", "01", "01"],
            ["01", "00", "00", "00", "00", "00", "00", "00", "01"],
            ["01", "00", "00", "00", "00", "00", "00", "00", "01"],
            ["01", "00", "00", "00", "00", "00", "00", "00", "01"],
            ["01", "00", "00", "00", "00", "00", "00", "00", "01"],
            ["01", "00", "00", "00", "00", "00", "00", "00", "01"],
            ["01", "01", "01", "01", "01", "01", "01", "01", "01"]
        ]
    })";
    WorldMap map;
    if (!WorldJsonLoader{}.loadFromString(world, map).success) {
        throw std::runtime_error("Could not load the distance shading test map.");
    }
    const Color wallColor = makeColor(160, 200, 120);
    const Color surfaceColor = makeColor(145, 208, 156);
    const Color spriteColor = makeColor(215, 60, 172);
    constexpr std::uint8_t alpha = 128;
    const auto install = [&](MapCell::TextureResourceKey key, Color color, std::uint8_t coverage = 255) {
        auto texture = std::make_shared<Texture>(64, 64);
        texture->setHasAlpha(coverage != 255);
        std::fill_n(texture->pixels(), 64 * 64, colorKeyRoom::withAlpha(color, coverage));
        map.applyTexture(key, std::move(texture));
    };
    install(0x01, wallColor);
    install(0x02, surfaceColor);
    install(colorKeyRoom::kSpriteKey, spriteColor, alpha);

    constexpr double scale = 40'000.0;
    constexpr OpenGLLighting lighting{ 0.8, 200.0 };
    const auto shade = [&](Color color, double projectedHeight) {
        const auto light = lighting.brightness * std::min(1.0, projectedHeight / lighting.depthShading);
        return makeColor(colorRed(color) * light, colorGreen(color) * light, colorBlue(color) * light);
    };
    auto camera = colorKeyRoom::makeCamera(kWidth, kHeight);
    camera.setPos({ 96.0, 224.0 });
    OpenGLRenderer opengl(scale);
    RaycastEngine software(scale);
    software.setBrightness(lighting.brightness);
    software.setDepthShadingLevel(lighting.depthShading);
    const auto compare = [&](const RenderSceneView& view, auto verify) {
        const auto& actual = opengl.render(view, kWidth, kHeight, lighting);
        software.renderToFrameBuffer(view, kWidth, kHeight);
        verify(actual);
        verify(software.frameBuffer());
    };
    constexpr int middle = kHeight / 2;
    constexpr int distanceRows = 64;
    constexpr int offCenter = kCenter + kWidth / 3;
    const auto farWall = shade(wallColor, std::floor(scale / 416.0));
    const auto floorDepth = scale * camera.getCenterProj() / distanceRows;
    const auto floorCenter = shade(surfaceColor, scale / floorDepth);
    const auto floorOffCenter = shade(surfaceColor, scale * std::cos(std::numbers::pi / 9.0) / floorDepth);

    compare({ camera, map }, [&](const FrameBuffer& frame) {
        expectPixel(frame, kCenter, middle, farWall, "distance shading on the far wall", 1);
        expectPixel(frame, kCenter, middle - distanceRows, floorCenter, "distance shading on the ceiling", 2);
        expectPixel(frame, kCenter, middle + distanceRows, floorCenter, "distance shading on the floor", 2);
        expectPixel(frame, offCenter, middle + distanceRows, floorOffCenter, "off-axis floor distance shading", 2);
    });

    auto sprite = colorKeyRoom::makeSprite();
    sprite.x = 416.0;
    sprite.y = 224.0;
    const std::array sprites{ sprite };
    compare({ camera, map, sprites }, [&](const FrameBuffer& frame) {
        const auto litSprite = shade(spriteColor, scale / 320.0);
        expectPixel(frame, kCenter, middle, blendColor(litSprite, farWall, alpha),
            "distance shading preserves translucent sprite coverage", 2);
    });

    camera.setPos({ 416.0, 224.0 });
    compare({ camera, map }, [&](const FrameBuffer& frame) {
        expectPixel(frame, kCenter, middle, shade(wallColor, std::floor(scale / 96.0)), "near wall brightness", 1);
    });
    std::cout << "Verified distance shading on walls, floor, ceiling, and a translucent sprite in both renderers.\n";

    camera.setPos({ 96.0, 224.0 });
    auto lightFixture = std::make_shared<WorldModelMesh>();
    lightFixture->textureKey = 0x02;
    lightFixture->vertices = {
        { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0 } },
        { { 1, -1, 0 }, { 0, 1, 0 }, { 1, 0 } },
        { { 0, -1, 1 }, { 0, 1, 0 }, { 0, 1 } }
    };
    lightFixture->indices = { 0, 1, 2 };
    const auto floorX = 96.0 + floorDepth;
    WorldModel fixture{ lightFixture, floorX + 30.0, 224.0, 0.0, 32.0 };
    map.setModels({ fixture });
    opengl.invalidateWorld();
    const auto& unlit = opengl.render({ camera, map }, kWidth, kHeight, lighting);
    const auto unlitFloor = unlit.pixel(kCenter, middle + distanceRows);
    const auto unlitWall = unlit.pixel(kCenter, middle);
    fixture.light = WorldModelLight{ { 1.0f, 0.5f, 0.0f }, 60.0, 1.0, 1.0 };
    map.setModels({ fixture });
    opengl.invalidateWorld();
    const auto& lit = opengl.render({ camera, map }, kWidth, kHeight, lighting);
    const auto litFloor = lit.pixel(kCenter, middle + distanceRows);
    // The OpenGL framebuffer is read back as BGRA.
    const auto red = [](Color pixel) { return (pixel >> 16) & 0xFF; };
    const auto blue = [](Color pixel) { return pixel & 0xFF; };
    if (red(litFloor) <= red(unlitFloor) + 15 || blue(litFloor) != blue(unlitFloor)
        || lit.pixel(kCenter, middle) != unlitWall) {
        throw std::runtime_error("The point light did not tint the floor within range while leaving the distant wall unchanged.");
    }
    // The column sits between the receiver and the lamp, behind the visible floor sample.
    map.setColumns({ WorldColumn{ floorX + 15.0, 224.0, 5, 28, 0x02 } });
    opengl.invalidateWorld();
    const auto& shadowed = opengl.render({ camera, map }, kWidth, kHeight, lighting);
    if (shadowed.pixel(kCenter, middle + distanceRows) != unlitFloor) {
        throw std::runtime_error("The column did not block the lamp on the floor sample.");
    }
    // A second lamp beside the first one reaches the same place, and every lamp has a shadow of its own.
    WorldModel other{ lightFixture, floorX, 224.0 - 30.0, 0.0, 32.0 };
    other.light = WorldModelLight{ { 0.0f, 0.5f, 1.0f }, 60.0, 1.0, 1.0 };
    map.setModels({ fixture, other });
    opengl.invalidateWorld();
    const auto secondLamp = opengl.render({ camera, map }, kWidth, kHeight, lighting).pixel(kCenter, middle + distanceRows);
    if (blue(secondLamp) <= blue(unlitFloor) + 15 || red(secondLamp) != red(unlitFloor)) {
        throw std::runtime_error("The lamps did not cast separate shadows.");
    }
    map.setColumns({ WorldColumn{ floorX + 15.0, 224.0, 5, 28, 0x02 }, WorldColumn{ floorX, 224.0 - 15.0, 5, 28, 0x02 } });
    opengl.invalidateWorld();
    if (opengl.render({ camera, map }, kWidth, kHeight, lighting).pixel(kCenter, middle + distanceRows) != unlitFloor) {
        throw std::runtime_error("The second column did not block the second lamp.");
    }
    map.setColumns({});
    map.setModels({});
    std::cout << "Verified point-light color, range and the shadows of two lamps on OpenGL world surfaces.\n";

    // Corners are darker with the ambient occlusion, and open surfaces are not.
    camera.setPos({ 300.0, 224.0 });
    const auto sample = [&](bool occlusion) {
        opengl.setAmbientOcclusion(occlusion);
        opengl.invalidateWorld();
        const auto& frame = opengl.render({ camera, map }, kWidth, kHeight, {}, OpenGLProjection::Panoramic);
        int corner = 255;
        for (int y = middle; y < kHeight; ++y) {
            corner = std::min(corner, static_cast<int>(red(frame.pixel(kCenter, y))));
        }
        return std::pair{ corner, static_cast<int>(red(frame.pixel(kCenter, middle))) };
    };
    const auto [plainCorner, plainWall] = sample(false);
    const auto [darkCorner, openWall] = sample(true);
    if (darkCorner > plainCorner - 8 || std::abs(openWall - plainWall) > 6) {
        throw std::runtime_error(std::format("Unexpected ambient occlusion: corner {} -> {}, wall {} -> {}.",
            plainCorner, darkCorner, plainWall, openWall));
    }
    opengl.setAmbientOcclusion(false);

    // A display on the wall shows another piece of its parts when the speed grows.
    const auto paint = [&](MapCell::TextureResourceKey key, Color left, Color right) {
        auto texture = std::make_shared<Texture>(8, 4);
        for (int i = 0; i < 32; ++i) texture->setPixel(i % 8, i / 8, colorKeyRoom::withAlpha(i % 8 < 4 ? left : right, 255));
        map.applyTexture(key, std::move(texture));
    };
    constexpr MapCell::TextureKey desk = 0x31, glow = 0x32, parts = 0x33;
    paint(desk, makeColor(0, 0, 0), makeColor(0, 0, 0));
    paint(glow, makeColor(0, 0, 0), makeColor(0, 0, 0));
    paint(parts, makeColor(220, 0, 0), makeColor(0, 220, 0));
    auto panel = InstrumentPanel::read(nlohmann::json::parse(R"({ "displays": [ { "window": [0, 0, 8, 4], "layers": [
        { "source": [0, 0, 4, 4], "tiles": true, "frame": { "signal": "speed", "scale": 0.01 }, "frames": 2, "frameStep": [4, 0] } ] } ] })"));
    panel->partsTexture = parts;
    auto screen = std::make_shared<WorldModelMesh>();
    screen->textureKey = desk;
    screen->material = WorldModelMaterial{ .emissiveTexture = glow, .instruments = std::make_shared<InstrumentPanel>(*panel) };
    for (const auto& [y, z] : { std::pair{ 1.0f, -1.0f }, { -1.0f, -1.0f }, { -1.0f, 1.0f }, { 1.0f, 1.0f } }) {
        screen->vertices.push_back({ { 0, y, z }, { -1, 0, 0 }, { (z + 1) / 2, (1 - y) / 2 } });
    }
    screen->indices = { 0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2 };
    map.setModels({ WorldModel{ screen, 400.0, 224.0, 0.0, 60.0 } });
    opengl.invalidateWorld();
    InstrumentReadings readings;
    for (const bool fast : { false, true }) {
        readings[InstrumentReadings::Time] += 1.0;
        readings[InstrumentReadings::Speed] = fast ? 150.0 : 0.0;
        RenderSceneView view{ camera, map };
        view.instruments = &readings;
        const auto pixel = opengl.render(view, kWidth, kHeight, {}, OpenGLProjection::Panoramic).pixel(kCenter, middle);
        const int first = colorRed(pixel), second = colorGreen(pixel); // Of the parts, which keep their byte order.
        if (fast ? second < first + 60 : first < second + 60) {
            throw std::runtime_error(std::format("The display did not follow the speed: {}, {}.", first, second));
        }
    }
    std::cout << "Verified ambient occlusion and a moving instrument.\n";
}

void verifyDirectionalSprites()
{
    const std::array<Cell, 49> cells{};
    WorldMap map;
    if (!map.setCells(cells.data(), 7, 7)) {
        throw std::runtime_error("Could not create the directional sprite test map.");
    }
    map.resizeCell(64, 64);
    auto background = std::make_shared<Texture>(1, 1);
    background->setPixel(0, 0, makeColor(34, 33, 22));
    map.applyTexture(MapCell::TRANSPARENT_TEXTURE_KEY, std::move(background));

    const std::array colors{
        makeColor(226, 35, 40), makeColor(36, 215, 72), makeColor(48, 71, 225), makeColor(221, 193, 47),
        makeColor(221, 64, 190), makeColor(43, 207, 204), makeColor(196, 128, 40), makeColor(121, 58, 206)
    };
    constexpr MapCell::TextureResourceKey firstKey = 0x110;
    std::vector<SpriteFrame> directions;
    for (std::size_t view = 0; view < colors.size(); ++view) {
        const auto key = firstKey + static_cast<MapCell::TextureResourceKey>(view);
        auto texture = std::make_shared<Texture>(1, 1);
        texture->setPixel(0, 0, colors[view]);
        map.applyTexture(key, std::move(texture));
        directions.push_back({ key });
    }

    auto sprites = std::array{ colorKeyRoom::makeSprite() };
    auto& sprite = sprites.front();
    sprite.x = 224.0;
    sprite.y = 224.0;
    sprite.animations.emplace_back("walk", DirectionalSpriteFrames{},
        std::vector{ DirectionalSpriteFrames({ { firstKey } }), DirectionalSpriteFrames(std::move(directions)) },
        100.0, true);
    if (!sprite.setAnimation("walk")) {
        throw std::runtime_error("Could not select the directional sprite animation.");
    }
    sprite.advanceAnimation(0.125);

    auto camera = colorKeyRoom::makeCamera(kWidth, kHeight);
    constexpr double scale = 24'576.0;
    OpenGLRenderer opengl(scale);
    RaycastEngine software(scale);
    software.setDepthShadingLevel(1.0);
    constexpr double fullTurn = 2.0 * std::numbers::pi;
    const auto verify = [&](double x, double y, std::size_t expectedView, const char* description) {
        camera.setPos({ x, y });
        const auto yaw = std::atan2(sprite.y - y, sprite.x - x);
        camera.setAlpha(static_cast<int>(std::lround(camera.deg360() * yaw / fullTurn)) - camera.degHalfVisual());
        const RenderSceneView scene{ camera, map, sprites };
        software.renderToFrameBuffer(scene, kWidth, kHeight);
        expectPixel(software.frameBuffer(), kCenter, kHeight / 2, colors[expectedView], description);
        const auto& frame = opengl.render(scene, kWidth, kHeight);
        expectPixel(frame, kCenter, kHeight / 2, colors[expectedView], description);
    };

    // The fractional camera position crosses a sector edge before the ray caster's integer position does.
    verify(324.5, 265.9, 0, "direction just before the front-right boundary");
    verify(324.5, 266.1, 1, "direction just after the front-right boundary");

    sprite.facingRadians = std::numbers::pi / 2.0;
    for (std::size_t view = 0; view < colors.size(); ++view) {
        const auto angle = sprite.facingRadians + fullTurn * view / colors.size();
        verify(sprite.x + 100.0 * std::cos(angle), sprite.y + 100.0 * std::sin(angle),
            view, "directional frame of the active animation");
    }
    std::cout << "Verified eight directions and a sector boundary in both renderers.\n";
}

void verifyViewWeapon()
{
    const std::array<Cell, 9> cells{};
    WorldMap map;
    if (!map.setCells(cells.data(), 3, 3)) {
        throw std::runtime_error("Could not create the view weapon test map.");
    }
    map.resizeCell(64, 64);
    const Color skyColor = makeColor(34, 33, 22);
    auto background = std::make_shared<Texture>(1, 1);
    background->setPixel(0, 0, skyColor);
    map.applyTexture(MapCell::TRANSPARENT_TEXTURE_KEY, std::move(background));

    const auto makeFrame = [](Color color, bool hasAlpha) {
        auto frame = std::make_shared<Texture>(13, 9);
        frame->setHasAlpha(hasAlpha);
        for (std::uint32_t y = 1; y < frame->height(); ++y) {
            for (std::uint32_t x = 1; x < frame->width(); ++x) {
                const auto alpha = (x + y) % 3 == 0 ? 128 : 255;
                frame->setPixel(x, y, colorKeyRoom::withAlpha(color, alpha));
            }
        }
        if (!hasAlpha) {
            frame->setPixel(4, 3, 0xff000000u);
        }
        return frame;
    };
    ViewWeapon weapon;
    weapon.setScreenHeightFraction(0.58);
    weapon.setAnchor(0.65, 1.0);
    weapon.setBaseOffset(6.0, 7.0);
    weapon.setBob(true, 1.0, 12.0, 8.0, 2.0);
    weapon.addAnimation({ "idle", { makeFrame(makeColor(220, 100, 40), true) }, 100.0, true });
    weapon.addAnimation({ "fire", { makeFrame(makeColor(48, 71, 225), true),
        makeFrame(makeColor(221, 193, 47), false) }, 80.0, false });
    if (!weapon.setAnimation("idle")) {
        throw std::runtime_error("Could not select the idle view weapon frame.");
    }

    Player camera(96, 96, 60, 101, 83);
    OpenGLRenderer opengl(24'576.0);
    RaycastEngine software(24'576.0);
    const auto compare = [&](int width, int height, const ViewWeapon* viewWeapon, const char* phase) {
        const RenderSceneView view{ camera, map, {}, viewWeapon };
        const auto& gl = opengl.render(view, width, height, { 0.8, 200.0 });
        software.renderToFrameBuffer(view, width, height);
        const auto& sw = software.frameBuffer();
        int weaponPixels = 0;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                expectPixel(gl, x, y, sw.pixel(x, y), phase);
                weaponPixels += (sw.pixel(x, y) & 0x00ffffffu) != skyColor;
            }
        }
        if ((weaponPixels != 0) != (viewWeapon != nullptr)) {
            throw std::runtime_error("Unexpected view weapon visibility.");
        }
    };

    compare(144, 117, &weapon, "idle weapon in the projection viewport");
    if (!weapon.restartAnimation("fire")) {
        throw std::runtime_error("Could not select the fire view weapon frame.");
    }
    compare(144, 117, &weapon, "first fire frame");
    weapon.advance(0.1, true);
    compare(80, 57, &weapon, "second fire frame with bob and clipping");
    weapon.advance(0.1, false);
    compare(144, 117, &weapon, "return to idle after firing");
    compare(144, 117, nullptr, "frame with no view weapon");
    std::cout << "Verified view weapon placement, animation, and alpha blending in both renderers.\n";
}

void verifyPanoramicProjection()
{
    const std::array<Cell, 64> cells{};
    WorldMap map;
    if (!map.setCells(cells.data(), 8, 8)) {
        throw std::runtime_error("Could not create the panoramic projection test map.");
    }
    map.resizeCell(64, 64);
    constexpr int height = 432;
    constexpr int wideWidth = 768;
    Player camera(128, 256, 60, height, height);
    camera.setAlpha(-camera.degHalfVisual());

    const auto centerColor = makeColor(179, 212, 63);
    const auto edgeColor = makeColor(96, 93, 229);
    const std::array colors{ centerColor, edgeColor };
    std::array<Sprite, 3> sprites;
    for (std::size_t index = 0; index < colors.size(); ++index) {
        auto texture = std::make_shared<Texture>(1, 1);
        texture->setPixel(0, 0, colors[index]);
        map.applyTexture(static_cast<MapCell::TextureResourceKey>(index + 1), std::move(texture));
    }
    for (std::size_t index = 0; index < sprites.size(); ++index) {
        auto& sprite = sprites[index];
        sprite.x = 256;
        sprite.y = 256 + (static_cast<int>(index) - 1) * 96;
        sprite.scale = 20;
        sprite.verticalOffset = 22;
        sprite.frames = DirectionalSpriteFrames({ { index == 1 ? 1u : 2u } });
    }
    const auto measure = [](const FrameBuffer& frame, Color color, int firstX, int endX) {
        int count = 0;
        for (int x = firstX; x < endX; ++x) {
            count += (frame.pixel(x, height / 2) & 0x00ffffffu) == color;
        }
        return count;
    };

    OpenGLRenderer renderer(24'576.0);
    const RenderSceneView view{ camera, map, sprites };
    const auto& square = renderer.render(view, height, height, {}, OpenGLProjection::Panoramic);
    const auto squareCenter = measure(square, centerColor, 0, height);
    if (squareCenter < 10 || measure(square, edgeColor, 0, height) != 0) {
        throw std::runtime_error("The square viewport should show only the centered sprite.");
    }
    const auto& wide = renderer.render(view, wideWidth, height, {}, OpenGLProjection::Panoramic);
    if (std::abs(measure(wide, centerColor, 0, wideWidth) - squareCenter) > 1
        || measure(wide, edgeColor, 0, wideWidth / 2) < 10
        || measure(wide, edgeColor, wideWidth / 2, wideWidth) < 10) {
        throw std::runtime_error("The panoramic viewport stretched the centered sprite or hid the side sprites.");
    }
    expectPixel(wide, wideWidth / 2, height / 2, centerColor, "forward aim in the panoramic viewport");

    const auto weaponColor = makeColor(208, 99, 121);
    auto weaponFrame = std::make_shared<Texture>(1, 1);
    weaponFrame->setPixel(0, 0, weaponColor);
    ViewWeapon weapon;
    weapon.setScreenHeightFraction(0.20);
    weapon.setAnchor(0.5, 1.0);
    weapon.addAnimation({ "idle", { std::move(weaponFrame) }, 100.0, true });
    weapon.setAnimation("idle");
    const auto& armed = renderer.render({ camera, map, sprites, &weapon },
        wideWidth, height, {}, OpenGLProjection::Panoramic);
    expectPixel(armed, wideWidth / 2, height - 1, weaponColor, "weapon centered at the bottom of the panoramic viewport");
    std::cout << "Verified extra lateral coverage, unchanged object scale, centered aim and weapon in panoramic projection.\n";
}

void renderLayeredWalls(const std::filesystem::path& directory)
{
    constexpr auto world = R"({
        "format": "nurcade.world",
        "version": 2,
        "grid": { "columns": 9, "rows": 5, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64 },
        "textures": {
            "01": { "file": "backdrop.png" }, "02": { "file": "near-glass.png" },
            "03": { "file": "far-glass.png" }, "04": { "file": "near-interior.png" },
            "05": { "file": "low-wall.png" }, "06": { "file": "upper-wall.png" },
            "07": { "file": "floor.png" }
        },
        "blocks": {
            "00": { "floor": { "texture": "07" } },
            "01": { "walls": [{ "texture": "01", "top": 128 }] },
            "02": { "walls": [{ "kind": "transparent", "texture": "02", "interiorTexture": "04" }] },
            "03": { "walls": [{ "kind": "transparent", "texture": "03" }] },
            "04": { "walls": [{ "texture": "05", "top": 40 }] },
            "05": { "floor": { "texture": "07" }, "walls": [{ "texture": "06", "bottom": 64, "top": 128 }] }
        },
        "cells": [
            ["01", "01", "01", "01", "01", "01", "01", "01", "01"],
            ["01", "00", "00", "02", "00", "03", "00", "00", "01"],
            ["01", "01", "01", "01", "01", "01", "01", "01", "01"],
            ["01", "00", "00", "04", "00", "05", "00", "00", "01"],
            ["01", "01", "01", "01", "01", "01", "01", "01", "01"]
        ]
    })";
    WorldMap map;
    if (!WorldJsonLoader{}.loadFromString(world, map).success) {
        throw std::runtime_error("Could not load the layered wall test map.");
    }
    const Color skyColor = makeColor(237, 199, 157);
    const Color backdrop = makeColor(91, 139, 63);
    const Color nearGlass = makeColor(172, 162, 37);
    const Color nearInterior = makeColor(219, 70, 126);
    const Color farGlass = makeColor(44, 190, 67);
    const Color lowWall = makeColor(185, 90, 43);
    const Color upperWall = makeColor(42, 114, 238);
    constexpr int alpha = 128;
    auto install = [&](MapCell::TextureResourceKey key, Color color, int opacity = 255) {
        auto texture = std::make_shared<Texture>(64, 64);
        texture->setHasAlpha(opacity != 255);
        std::fill_n(texture->pixels(), 64 * 64, colorKeyRoom::withAlpha(color, opacity));
        map.applyTexture(key, std::move(texture));
    };
    install(MapCell::TRANSPARENT_TEXTURE_KEY, skyColor);
    install(0x01, backdrop);
    install(0x02, nearGlass, alpha);
    install(0x03, farGlass, alpha);
    install(0x04, nearInterior, alpha);
    install(0x05, lowWall);
    install(0x06, upperWall);
    install(0x07, makeColor(97, 104, 119));
    install(colorKeyRoom::kSpriteKey, colorKeyRoom::kSpriteColor);

    constexpr double scale = 24'576.0;
    auto camera = colorKeyRoom::makeCamera(kWidth, kHeight);
    auto sprites = std::array{ colorKeyRoom::makeSprite() };
    OpenGLRenderer opengl(scale);
    RaycastEngine software(scale);
    software.setDepthShadingLevel(1.0);
    std::filesystem::create_directories(directory);

    const auto nearOver = [&](Color background) {
        return blendColor(nearGlass, blendColor(nearInterior, background, alpha), alpha);
    };
    const auto bothOver = [&](Color background) {
        return nearOver(blendColor(farGlass, blendColor(farGlass, background, alpha), alpha));
    };
    const auto save = [&](const std::filesystem::path& name, const FrameBuffer& frame) {
        writePng(directory / name, frame.width(), frame.height(), frame.pixels());
    };
    constexpr int middle = kHeight / 2;
    sprites.front().x = 416.0;
    const RenderSceneView glassView{ camera, map, sprites };
    const auto& glass = opengl.render(glassView, kWidth, kHeight);
    software.renderToFrameBuffer(glassView, kWidth, kHeight);
    const auto legacyGlassPixel = software.frameBuffer().pixel(kCenter, middle) & 0x00ffffffu;
    std::cout << "Center through both glass cells (software, OpenGL, expected): "
        << legacyGlassPixel << ", " << (glass.pixel(kCenter, middle) & 0x00ffffffu)
        << ", " << bothOver(colorKeyRoom::kSpriteColor) << '\n';
    expectPixel(glass, kCenter, middle, bothOver(colorKeyRoom::kSpriteColor),
        "both sides of both transparent cells over the sprite", 3);
    save("layered-glass-opengl.png", glass);
    save("layered-glass-software.png", software.frameBuffer());

    camera.rotate(6.0 * camera.deg360() / 360.0);
    expectPixel(opengl.render({ camera, map }, kWidth, kHeight), kCenter, middle, bothOver(backdrop),
        "four glass faces viewed at an angle", 3);
    camera.setAlpha(-camera.degHalfVisual());

    sprites.front().x = 288.0;
    const auto nearTint = nearOver(colorKeyRoom::kSpriteColor);
    expectPixel(opengl.render(glassView, kWidth, kHeight), kCenter, middle, nearTint,
        "sprite between transparent cells in OpenGL", 2);
    software.renderToFrameBuffer(glassView, kWidth, kHeight);
    expectPixel(software.frameBuffer(), kCenter, middle, nearTint,
        "sprite between transparent cells in software", 2);

    sprites.front().x = 160.0;
    expectPixel(opengl.render(glassView, kWidth, kHeight), kCenter, middle, colorKeyRoom::kSpriteColor,
        "sprite in front of both transparent cells");

    camera.setPos({ 96.0, 224.0 });
    const RenderSceneView raisedView{ camera, map };
    const auto& raised = opengl.render(raisedView, kWidth, kHeight);
    software.renderToFrameBuffer(raisedView, kWidth, kHeight);
    expectPixel(raised, kCenter, 215, upperWall, "raised wall visible over the low wall");
    expectPixel(raised, kCenter, 240, upperWall, "underside of the raised wall");
    expectPixel(raised, kCenter, 249, backdrop, "back wall through the gap under the raised span");
    expectPixel(raised, kCenter, middle, lowWall, "near low wall occludes the back wall");
    expectPixel(software.frameBuffer(), kCenter, middle, lowWall, "low wall in software");
    std::cout << "Raised wall probe (software, OpenGL): "
        << (software.frameBuffer().pixel(kCenter, 215) & 0x00ffffffu)
        << ", " << (raised.pixel(kCenter, 215) & 0x00ffffffu) << '\n';
    save("upper-wall-opengl.png", raised);
    save("upper-wall-software.png", software.frameBuffer());
    std::cout << "Verified layered glass, sprite occlusion, and raised walls.\n";
}

// Draws the objects that replace sprites: intact, breaking apart, and settled on the floor.
// With enemies, it draws the rigged actors in a lit room instead.
void renderBreakables(const std::filesystem::path& world, const std::filesystem::path& directory, bool enemies = false)
{
    std::ifstream file(world);
    auto document = nlohmann::json::parse(file);
    auto& textures = document["textures"];
    nlohmann::json room = {
        { "format", "nurcade.world" }, { "version", 3 },
        { "grid", { { "columns", 5 }, { "rows", 5 }, { "cellWidth", 512 }, { "cellDepth", 512 }, { "defaultWallHeight", 512 } } },
        { "textures", textures },
        { "blocks", { { "00", { { "floor", { { "texture", "97" }, { "height", 0 } } } } } } },
        { "modelAssets", document["modelAssets"] }, { "spriteModels", document["spriteModels"] },
        { "cells", nlohmann::json(5, nlohmann::json(5, "00")) }
    };
    if (enemies) {
        room["models"] = { { { "asset", "Ash pile" }, { "xCell", 3.3 }, { "yCell", 3.3 }, { "scaleCells", 0.01 },
            { "elevationCells", 0.95 }, { "light", { { "color", "#FFF0D9" }, { "rangeCells", 3.5 }, { "intensity", 1.6 } } } } };
    }
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(room.dump(), map);
    if (!loaded.success) {
        throw std::runtime_error(loaded.errors.front());
    }
    for (const auto& [id, texture] : textures.items()) {
        const auto key = static_cast<MapCell::TextureKey>(std::stoi(id, nullptr, 16));
        if (id == "97" || map.usesModelTexture(key)) {
            map.applyTexture(key, loadTextureFromFile((world.parent_path() / texture["file"].get<std::string>()).string(), 0, 0));
        }
    }

    Player camera(0, 0, 90, kWidth, kHeight);
    camera.setPos({ 1280.0, 1792.0 });
    camera.setAlpha(static_cast<int>(camera.deg360() * 3 / 4) - camera.degHalfVisual());
    OpenGLRenderer renderer(kOpaqueRoomProjectionScale * 8);
    std::filesystem::create_directories(directory);
    const auto draw = [&](const char* name, const char* spriteSet, double scale, double time, double facingRadians = 0.0) {
        std::array<Sprite, 1> sprites;
        auto& sprite = sprites.front();
        sprite.x = 1280.0;
        sprite.y = 1152.0;
        sprite.scale = 512.0 * scale;
        sprite.facingRadians = facingRadians;
        sprite.model = map.spriteModel(spriteSet);
        sprite.modelTimeSeconds = time;
        if (!sprite.model) {
            throw std::runtime_error(std::string("No sprite model for ") + spriteSet);
        }
        const auto& frame = renderer.render({ camera, map, sprites }, kWidth, kHeight);
        writePng(directory / (std::string(name) + ".png"), frame.width(), frame.height(), frame.pixels());
    };
    constexpr auto settled = std::numeric_limits<double>::infinity();
    if (enemies) {
        camera.setPos({ 1280.0, 1740.0 });
        const auto pose = [&](const std::string& name, const char* spriteSet, double scale, const char* animation, double time, double turn) {
            std::array<Sprite, 1> sprites;
            auto& sprite = sprites.front();
            sprite.x = 1280.0;
            sprite.y = 1152.0;
            sprite.scale = 512.0 * scale;
            sprite.facingRadians = std::numbers::pi / 2 + turn;
            sprite.activeAnimation = animation;
            sprite.animationTimeSeconds = time;
            sprite.model = map.spriteModel(spriteSet);
            if (!sprite.model || !sprite.model->rig) {
                throw std::runtime_error(std::string("No rigged model for ") + spriteSet);
            }
            const auto& frame = renderer.render({ camera, map, sprites }, kWidth, kHeight, { 0.45, 100000.0 });
            writePng(directory / (name + ".png"), frame.width(), frame.height(), frame.pixels());
        };
        for (const auto& [spriteSet, scale] : { std::pair{ "sheet_brute", 0.75 }, { "missile_brute", 0.85 },
                 { "soldier", 0.7 }, { "argine07", 0.7 },
                 { "guide_robot", 0.72 }, { "hover_sentinel", 0.9 } }) {
            const std::string name = spriteSet;
            pose(name + "-idle", spriteSet, scale, "idle", 0.0, 0.0);
            pose(name + "-walk", spriteSet, scale, "walk", 0.2, 0.8);
            pose(name + "-back", spriteSet, scale, "idle", 0.0, 3.6);
            pose(name + "-attack", spriteSet, scale, "attack", 0.0, 0.45);
            if (map.spriteModel(spriteSet)->rig->clips.contains("death")) {
                for (const auto time : { 0.1, 0.25, 0.5, 0.85, 1.1, 1.5, 4.0 }) {
                    pose(name + "-death-" + std::to_string(time).substr(0, 4), spriteSet, scale, "death", time, 0.6);
                }
                camera.setPos({ 1280.0, 1560.0 });
                pose(name + "-close-front", spriteSet, scale, "idle", 0.0, 0.0);
                pose(name + "-close-left", spriteSet, scale, "idle", 0.0, 0.8);
                pose(name + "-close-side", spriteSet, scale, "idle", 0.0, 1.57);
                pose(name + "-close-back", spriteSet, scale, "idle", 0.0, 3.6);
                camera.setPos({ 1280.0, 1420.0 });
                pose(name + "-detail-front", spriteSet, scale, "idle", 0.0, 0.0);
                pose(name + "-detail-left", spriteSet, scale, "idle", 0.0, 0.8);
                camera.setPos({ 1280.0, 1960.0 }); // The whole body and the pool.
                pose(name + "-dead-side", spriteSet, scale, "death", 4.0, 1.57);
                pose(name + "-dead-front", spriteSet, scale, "death", 4.0, 0.3);
                pose(name + "-dead-back", spriteSet, scale, "death", 4.0, 3.6);
                camera.setPos({ 1280.0, 1740.0 });
            }
        }
        draw("guide-debris-1", "guide_robot_debris", 0.55, 0.2);
        draw("guide-debris-2", "guide_robot_debris", 0.55, settled);
        draw("sentinel-debris-1", "hover_sentinel_debris", 0.55, 0.2);
        draw("sentinel-debris-2", "hover_sentinel_debris", 0.55, settled);
        return;
    }
    draw("plant-0-intact", "item_potted_plant", 0.54, settled);
    draw("plant-1", "broken_vase_256", 0.58, 0.0);
    draw("plant-2", "broken_vase_256", 0.58, 0.2);
    draw("plant-3", "broken_vase_256", 0.58, 0.45);
    draw("plant-4-settled", "broken_vase_256", 0.58, settled);
    draw("ammo-0-intact", "item_ammo_box", 0.3, settled);
    draw("ammo-1", "ash_pile", 0.48, 0.15);
    draw("ammo-2", "ash_pile", 0.48, 0.45);
    draw("ammo-3-settled", "ash_pile", 0.48, settled);
    // Both fronts look toward the camera, then turn by 50 degrees.
    constexpr auto front = std::numbers::pi / 2;
    draw("computer-front", "item_computer", 0.34, settled, front);
    draw("computer-angle", "item_computer", 0.34, settled, front + 0.87);
    draw("medikit-front", "item_medikit", 0.28, settled, front);
    draw("medikit-angle", "item_medikit", 0.28, settled, front + 0.87);
    draw("toolbox-front", "item_toolbox", 0.32, settled, front);
    draw("toolbox-angle", "item_toolbox", 0.32, settled, front + 0.87);
    draw("crate-front", "item_supply_crate", 0.38, settled, front);
    draw("crate-angle", "item_supply_crate", 0.38, settled, front + 0.87);
    draw("spool-front", "item_wire_spool", 0.5, settled, front);
    draw("spool-angle", "item_wire_spool", 0.5, settled, front + 0.87);
    draw("barrel-0-front", "item_hazard_barrel", 0.42, settled, front);
    draw("barrel-1-angle", "item_hazard_barrel", 0.42, settled, front + 0.87);
    draw("barrel-2", "hazard_barrel_debris", 0.48, 0.0, front);
    draw("barrel-3", "hazard_barrel_debris", 0.48, 0.15, front);
    draw("barrel-4", "hazard_barrel_debris", 0.48, 0.45, front);
    draw("barrel-5-settled", "hazard_barrel_debris", 0.48, settled, front);
    draw("oxygen-0-front", "item_oxygen_tank", 0.36, settled, front);
    draw("oxygen-1-angle", "item_oxygen_tank", 0.36, settled, front + 0.87);
    draw("oxygen-2", "oxygen_tank_debris", 0.48, 0.0, front);
    draw("oxygen-3", "oxygen_tank_debris", 0.48, 0.15, front);
    draw("oxygen-4", "oxygen_tank_debris", 0.48, 0.45, front);
    draw("oxygen-5-settled", "oxygen_tank_debris", 0.48, settled, front);
}

} // namespace

int wmain(int argc, wchar_t* argv[])
{
    try {
        if (argc == 4 && std::wstring_view(argv[1]) == L"--breakables") {
            renderBreakables(argv[2], argv[3]);
            return 0;
        }
        if (argc == 4 && std::wstring_view(argv[1]) == L"--enemies") {
            renderBreakables(argv[2], argv[3], true);
            return 0;
        }
        if (argc == 3 && std::wstring_view(argv[1]) == L"--cutout") {
            renderCutoutRoom(argv[2]);
            return 0;
        }
        if (argc == 3 && std::wstring_view(argv[1]) == L"--glass") {
            renderGlassRoom(argv[2]);
            return 0;
        }
        if (argc == 3 && std::wstring_view(argv[1]) == L"--layers") {
            renderLayeredWalls(argv[2]);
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
                "[output.png | --cutout output.png | --glass output.png | --layers directory | --export-room directory | --breakables world.json directory]");
        }

        verifySolidDiagonalWall();
        verifyRamp();
        verifyWallProjection();
        verifyDoorFrames();
        verifyLockedDoorOverlay();
        verifyAnimatedWallOverlay();
        verifyDistanceShading();
        verifyDirectionalSprites();
        verifyViewWeapon();
        verifyPanoramicProjection();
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
        verifySphericalPanorama();
        return 0;
    }
    catch (const std::exception& error) {
        std::cerr << "nuRCADE OpenGL preview: " << error.what() << '\n';
        return 1;
    }
}
