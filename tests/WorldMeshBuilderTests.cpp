#include "WorldJsonLoader.h"
#include "WorldMeshBuilder.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>

namespace {

const WorldMeshQuad* findQuad(const WorldMesh& mesh, MapCell::TextureKey texture)
{
    const auto found = std::find_if(mesh.quads.begin(), mesh.quads.end(),
        [texture](const WorldMeshQuad& quad) { return quad.textureKey == texture; });
    return found == mesh.quads.end() ? nullptr : &*found;
}

void expectVertex(
    const WorldMesh& mesh,
    const WorldMeshQuad& quad,
    std::size_t index,
    const WorldMeshVertex& expected)
{
    const auto& actual = mesh.vertices.at(mesh.indices.at(quad.firstIndex + index));
    EXPECT_FLOAT_EQ(actual.x, expected.x);
    EXPECT_FLOAT_EQ(actual.y, expected.y);
    EXPECT_FLOAT_EQ(actual.z, expected.z);
    EXPECT_FLOAT_EQ(actual.u, expected.u);
    EXPECT_FLOAT_EQ(actual.v, expected.v);
}

} // namespace

TEST(WorldMeshBuilderTests, BuildsIndexedTexturedRoomInWorldUnits)
{
    constexpr auto room = R"({
        "format": "nurcade.world",
        "version": 2,
        "grid": { "columns": 3, "rows": 3, "cellWidth": 64, "cellDepth": 96, "defaultWallHeight": 96 },
        "textures": {
            "01": { "file": "wall.png" },
            "02": { "file": "floor.png" },
            "03": { "file": "ceiling.png" },
            "04": { "file": "west_face.png" }
        },
        "blocks": {
            "00": {
                "floor": { "texture": "02", "height": 0 },
                "ceiling": { "texture": "03", "height": 96 }
            },
            "01": { "walls": [{ "texture": "01" }] },
            "02": { "walls": [{ "texture": "01", "faceTextures": { "west": "04" } }] }
        },
        "cells": [
            ["01", "01", "01"],
            ["01", "00", "02"],
            ["01", "01", "01"]
        ]
    })";

    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(room, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);

    const auto mesh = WorldMeshBuilder{}.build(map);
    ASSERT_EQ(34u, mesh.quads.size()); // Eight blocks with four faces, plus floor and ceiling.
    ASSERT_EQ(mesh.quads.size() * 4, mesh.vertices.size());
    ASSERT_EQ(mesh.quads.size() * WorldMeshQuad::kIndexCount, mesh.indices.size());

    constexpr std::array<std::uint32_t, 6> cornerOrder{ 0, 1, 2, 0, 2, 3 };
    for (std::size_t i = 0; i < mesh.quads.size(); ++i) {
        const auto firstIndex = i * cornerOrder.size();
        EXPECT_EQ(firstIndex, mesh.quads[i].firstIndex);
        for (std::size_t j = 0; j < cornerOrder.size(); ++j) {
            EXPECT_EQ(i * 4 + cornerOrder[j], mesh.indices[firstIndex + j]);
        }
    }

    const auto* floor = findQuad(mesh, 0x02);
    ASSERT_NE(nullptr, floor);
    expectVertex(mesh, *floor, 0, { 64, 0, 96, 0, 0 });
    expectVertex(mesh, *floor, 1, { 64, 0, 192, 0, 1 });
    expectVertex(mesh, *floor, 2, { 128, 0, 192, 1, 1 });

    const auto* ceiling = findQuad(mesh, 0x03);
    ASSERT_NE(nullptr, ceiling);
    expectVertex(mesh, *ceiling, 0, { 64, 96, 96, 0, 0 });
    expectVertex(mesh, *ceiling, 1, { 128, 96, 96, 1, 0 });
    expectVertex(mesh, *ceiling, 2, { 128, 96, 192, 1, 1 });

    const auto* westFace = findQuad(mesh, 0x04);
    ASSERT_NE(nullptr, westFace);
    expectVertex(mesh, *westFace, 0, { 128, 0, 96, 0, 1 });
    expectVertex(mesh, *westFace, 1, { 128, 0, 192, 1, 1 });
    expectVertex(mesh, *westFace, 2, { 128, 96, 192, 1, 0 });
}

TEST(WorldMeshBuilderTests, HonorsWallHeightsAndOmitsDisabledOrNonOpaqueSurfaces)
{
    using namespace nu::rcade;

    WorldMap map;
    const Cell cells[]{ 0 };
    ASSERT_TRUE(map.setCells(cells, 1, 1));
    map.resizeCell(64, 96);

    BlockDefinition block;
    block.ceiling = { MapCell::TRANSPARENT_TEXTURE_KEY, 96, true };
    WallSpan solid{ 0x01, 12, 72, WallSpanKind::Solid, true };
    solid.facesEnabled[static_cast<std::size_t>(WallFace::East)] = false;
    solid.faceTextureKeys[static_cast<std::size_t>(WallFace::North)] = MapCell::TRANSPARENT_TEXTURE_KEY;
    solid.faceTextureKeys[static_cast<std::size_t>(WallFace::South)] = 0x02;
    block.walls.push_back(solid);
    block.walls.emplace_back(0x03, 0, 96, WallSpanKind::Transparent, false);
    map.setBlockDefinition(1, block);
    map.setBlockId(0, 0, 1);

    const auto mesh = WorldMeshBuilder{}.build(map);
    ASSERT_EQ(2u, mesh.quads.size());
    EXPECT_EQ(nullptr, findQuad(mesh, 0x03));
    EXPECT_EQ(nullptr, findQuad(mesh, MapCell::TRANSPARENT_TEXTURE_KEY));

    const auto* southFace = findQuad(mesh, 0x02);
    ASSERT_NE(nullptr, southFace);
    expectVertex(mesh, *southFace, 0, { 0, 12, 96, 0, 1 });
    expectVertex(mesh, *southFace, 1, { 64, 12, 96, 1, 1 });
    expectVertex(mesh, *southFace, 2, { 64, 72, 96, 1, 0 });

    const auto* westFace = findQuad(mesh, 0x01);
    ASSERT_NE(nullptr, westFace);
    expectVertex(mesh, *westFace, 0, { 0, 12, 0, 0, 1 });
    expectVertex(mesh, *westFace, 2, { 0, 72, 96, 1, 0 });
}
