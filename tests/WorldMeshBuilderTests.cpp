#include "ActorSystem.h"
#include "OpaqueRoom.h"
#include "SpriteCollection.h"
#include "WorldJsonLoader.h"
#include "WorldMeshBuilder.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <numbers>

namespace {

const WorldMeshSurface* findQuad(const WorldMesh& mesh, MapCell::TextureKey texture)
{
    const auto found = std::find_if(mesh.surfaces.begin(), mesh.surfaces.end(),
        [texture](const WorldMeshSurface& quad) { return quad.textureKey == texture; });
    return found == mesh.surfaces.end() ? nullptr : &*found;
}

void expectVertex(
    const WorldMesh& mesh,
    const WorldMeshSurface& quad,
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
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(opaqueRoom::kWorld, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);

    const auto mesh = WorldMeshBuilder{}.build(map);
    ASSERT_EQ(34u, mesh.surfaces.size()); // Eight blocks with four faces, plus floor and ceiling.
    ASSERT_EQ(mesh.surfaces.size() * 4, mesh.vertices.size());
    ASSERT_EQ(mesh.surfaces.size() * WorldMeshSurface::kQuadIndexCount, mesh.indices.size());

    constexpr std::array<std::uint32_t, 6> cornerOrder{ 0, 1, 2, 0, 2, 3 };
    for (std::size_t i = 0; i < mesh.surfaces.size(); ++i) {
        const auto firstIndex = i * cornerOrder.size();
        EXPECT_EQ(firstIndex, mesh.surfaces[i].firstIndex);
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

TEST(WorldMeshBuilderTests, ModelsKeepTheirSmoothNormalsAndTurnThemWithTheModel)
{
    const std::string world = R"({
        "format": "nurcade.world",
        "version": 3,
        "grid": {"columns": 1, "rows": 1, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
        "textures": {"01": {"file": "floor.png"},"02": {"file": "model.png"}},
        "blocks": {"00": {"floor": {"texture": "01", "height": 0}}},
        "modelAssets": {"triangle": {"texture": "02", "vertices": [
          [0,0,0,0,0.6,0.8,0,0], [1,0,0,0,0,1,1,0], [0,1,0,0,1,0,0,1]
        ], "indices": [0,1,2]}},
        "layers": [{"id": "hall", "cells": [["00"]], "models": [
          {"asset": "triangle", "xCell": 0.5, "yCell": 0.5, "yawDegrees": 90, "scaleCells": 0.5}
        ]}]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map, "hall");
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    const auto mesh = WorldMeshBuilder{}.build(map);

    const auto* model = findQuad(mesh, 0x02);
    ASSERT_NE(nullptr, model);
    const auto normal = [&](const WorldMeshSurface& surface, std::size_t index) {
        return mesh.vertices.at(mesh.indices.at(surface.firstIndex + index)).normal;
    };
    // The front of the model looks along Z. A quarter turn brings it along X.
    EXPECT_NEAR(0.8f, std::abs(normal(*model, 0)[0]), 1.0e-5f);
    EXPECT_NEAR(0.6f, normal(*model, 0)[1], 1.0e-5f);
    EXPECT_NEAR(0.0f, normal(*model, 0)[2], 1.0e-5f);
    EXPECT_NEAR(1.0f, std::abs(normal(*model, 1)[0]), 1.0e-5f);
    EXPECT_NEAR(1.0f, normal(*model, 2)[1], 1.0e-5f);

    // Flat surfaces leave it empty, and the renderer reads it from the triangle.
    const auto* floor = findQuad(mesh, 0x01);
    ASSERT_NE(nullptr, floor);
    EXPECT_EQ((std::array<float, 3>{}), normal(*floor, 0));
}

TEST(WorldMeshBuilderTests, PlacesAndTransformsAnImportedModelOnItsLayer)
{
    const std::string world = R"({
        "format": "nurcade.world",
        "version": 3,
        "grid": {"columns": 2, "rows": 1, "cellWidth": 64, "cellDepth": 96, "defaultWallHeight": 96},
        "textures": {"01": {"file": "floor.png"},"02": {"file": "model.png"}},
        "blocks": {"00": {"floor": {"texture": "01", "height": 16}}},
        "modelAssets": {"triangle": {"texture": "02", "vertices": [
          [0,0,0,0,1,0,0,0], [1,0,0,0,1,0,1,0], [0,1,1,0,1,0,0,1]
        ], "indices": [0,1,2]}},
        "layers": [
          {"id": "court", "cells": [["00", "00"]], "models": [
            {"asset": "triangle", "xCell": 1.25, "yCell": 0.5, "yawDegrees": 90, "scaleCells": 0.5, "elevationCells": 0.25,
             "light": {"color": "#FFC080", "rangeCells": 2, "intensity": 1.5, "heightFraction": 0.8}}
          ]},
          {"id": "hall", "cells": [["00", "00"]]}
        ]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map, "court");
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    ASSERT_EQ(1u, map.getModels().size());
    ASSERT_TRUE(map.getModels()[0].light.has_value());
    const auto& light = *map.getModels()[0].light;
    EXPECT_FLOAT_EQ(1.0f, light.color[0]);
    EXPECT_FLOAT_EQ(192.0f / 255.0f, light.color[1]);
    EXPECT_DOUBLE_EQ(192.0, light.range);
    EXPECT_DOUBLE_EQ(1.5, light.intensity);
    EXPECT_DOUBLE_EQ(0.8, light.heightFraction);
    EXPECT_FALSE(map.isSolidAtWorld(80, 48));
    EXPECT_DOUBLE_EQ(40.0, map.modelBaseHeight(map.getModels().front()));

    const auto mesh = WorldMeshBuilder{}.build(map);
    ASSERT_EQ(3u, mesh.surfaces.size());
    const auto& model = mesh.surfaces.back();
    ASSERT_EQ(3u, model.indexCount);
    EXPECT_EQ(0x02, model.textureKey);
    expectVertex(mesh, model, 0, { 80, 40, 48, 0, 0 });
    expectVertex(mesh, model, 1, { 80, 40, 96, 1, 0 });
    expectVertex(mesh, model, 2, { 32, 88, 48, 0, 1 });

    ASSERT_TRUE(WorldJsonLoader{}.loadFromString(world, map, "hall").success);
    EXPECT_TRUE(map.getModels().empty());
}

TEST(WorldMeshBuilderTests, SpriteModelsStayOutOfTheStaticWorldMesh)
{
    const std::string world = R"({
        "format": "nurcade.world", "version": 3,
        "grid": {"columns": 1, "rows": 1, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
        "textures": {"01": {"file": "floor.png"}, "02": {"file": "model.png"}},
        "blocks": {"00": {"floor": {"texture": "01", "height": 0}}},
        "modelAssets": {"shard": {"texture": "02", "vertices": [
          [0,0,0,0,1,0,0,0], [1,0,0,0,1,0,1,0], [0,1,1,0,1,0,0,1]
        ], "indices": [0,1,2]}},
        "spriteModels": {"jar": {"asset": "shard", "debris": "vase"}, "vase": {"asset": "shard", "scale": 0.5, "growSeconds": 2, "replacesEffect": true, "fragments": [
          {"asset": "shard", "from": [0,1,0], "to": [2,0.25,0], "axis": [0,2,0], "degrees": 90, "arc": 0.5, "seconds": 2}
        ]}},
        "cells": [["00"]]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    EXPECT_TRUE(map.usesModelTexture(0x02));
    EXPECT_EQ(nullptr, map.spriteModel("other"));
    ASSERT_NE(nullptr, map.spriteModel("jar"));
    EXPECT_EQ("vase", map.spriteModel("jar")->debris);
    const auto model = map.spriteModel("vase");
    ASSERT_NE(nullptr, model);
    EXPECT_TRUE(model->replacesEffect);
    EXPECT_FLOAT_EQ(0.0f, model->growth(0));
    EXPECT_FLOAT_EQ(0.5f, model->growth(1));
    EXPECT_EQ(1u, WorldMeshBuilder{}.build(map).surfaces.size());

    ASSERT_EQ(1u, model->fragments.size());
    const auto& fragment = model->fragments.front();
    const auto start = SpriteModel::fragmentTransform(fragment, 0);
    EXPECT_FLOAT_EQ(1.0f, start[0]);
    EXPECT_FLOAT_EQ(0.0f, start[12]);
    EXPECT_FLOAT_EQ(1.0f, start[13]);
    EXPECT_GT(SpriteModel::fragmentTransform(fragment, 0.4)[13], 1.0f);
    for (const auto time : { 2.0, std::numeric_limits<double>::infinity() }) {
        const auto rest = SpriteModel::fragmentTransform(fragment, time);
        EXPECT_FLOAT_EQ(2.0f, rest[12]);
        EXPECT_FLOAT_EQ(0.25f, rest[13]);
        EXPECT_NEAR(0.0f, rest[0], 1e-6f);
        EXPECT_NEAR(-1.0f, rest[2], 1e-6f);
    }

    const auto rejects = [&](const std::string& from, const std::string& to) {
        auto broken = world;
        broken.replace(broken.find(from), from.size(), to);
        WorldMap target;
        return !WorldJsonLoader{}.loadFromString(broken, target).success;
    };
    EXPECT_TRUE(rejects("\"axis\": [0,2,0]", "\"axis\": [0,0,0]"));
    EXPECT_TRUE(rejects("\"debris\": \"vase\"", "\"debris\": \"missing\""));
    EXPECT_TRUE(rejects("\"seconds\": 2}", "\"seconds\": 0}"));
    EXPECT_TRUE(rejects("{\"asset\": \"shard\", \"scale\"", "{\"asset\": \"missing\", \"scale\""));
}

TEST(WorldMeshBuilderTests, BoundedWallUsesTheSameFootprintForDrawingAndMovement)
{
    std::string world = R"({
        "format": "nurcade.world", "version": 3,
        "grid": {"columns": 3, "rows": 1, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
        "textures": {"01": {"file": "floor.png"}, "02": {"file": "wall.png"}, "03": {"file": "facade.png"}},
        "blocks": {
          "00": {"floor": {"texture": "01", "height": 0}},
          "01": {"floor": {"texture": "01", "height": 0}, "walls": [
            {"texture": "02", "top": 48, "footprint": {"minX": 0.375, "minZ": 0, "maxX": 0.625, "maxZ": 1},
             "faceTextures": {"south": "03"}},
            {"texture": "01", "bottom": 56, "top": 64,
             "footprint": {"minX": 0.375, "minZ": 0, "maxX": 0.625, "maxZ": 1}}
          ]}
        },
        "cells": [["00","01","00"]]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    const auto mesh = WorldMeshBuilder{}.build(map);
    const auto* wall = findQuad(mesh, 0x02);
    ASSERT_NE(nullptr, wall);
    expectVertex(mesh, *wall, 0, { 104, 0, 0, 0, 1 });
    expectVertex(mesh, *wall, 1, { 88, 0, 0, 1, 1 });
    EXPECT_EQ(4, std::count_if(mesh.surfaces.begin(), mesh.surfaces.end(), [](const auto& face) {
        return face.textureKey == 0x02;
    }));
    const auto* facade = findQuad(mesh, 0x03);
    ASSERT_NE(nullptr, facade);
    expectVertex(mesh, *facade, 0, { 88, 0, 64, 0.375f, 1 });
    expectVertex(mesh, *facade, 2, { 104, 48, 64, 0.625f, 0.25f });

    EXPECT_FALSE(map.isSolidAtWorld(80, 32));
    EXPECT_TRUE(map.isSolidAtWorld(96, 32));
    EXPECT_FALSE(map.blocksMovement({ 72, 32 }, { 80, 32 }, 4));
    EXPECT_TRUE(map.blocksMovement({ 72, 32 }, { 87, 32 }, 4));
    EXPECT_TRUE(map.blocksMovement({ 116, 32 }, { 104, 32 }, 4));
    EXPECT_FALSE(map.blocksLineOfSight({ 74, 32 }, { 80, 32 }));
    EXPECT_TRUE(map.blocksLineOfSight({ 74, 32 }, { 110, 32 }));
    EXPECT_TRUE(map.blocksLineOfSight({ 110, 32 }, { 74, 32 }));

    const auto version = world.find("\"version\": 3");
    ASSERT_NE(std::string::npos, version);
    world[version + sizeof("\"version\": ") - 1] = '2';
    EXPECT_FALSE(WorldJsonLoader{}.loadFromString(world, map).success);
}

TEST(WorldMeshBuilderTests, WalksThroughRotatedModelOpeningAndFollowsItsRamp)
{
    const std::string world = R"({
        "format": "nurcade.world", "version": 3,
        "grid": {"columns": 3, "rows": 3, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
        "textures": {"01": {"file": "floor.png"}, "02": {"file": "model.png"}},
        "blocks": {"00": {"floor": {"texture": "01", "height": 4}}},
        "modelAssets": {"transport": {"texture": "02", "vertices": [
          [-0.5,0,-1,0,1,0,0,0], [0.5,0,0.5,0,1,0,1,0], [0,1,0,0,1,0,0,1]
        ], "indices": [0,1,2], "walkway": {
          "floors": [[-1,-0.5,0.5,0.5,0,0.25], [-0.5,0.5,0.5,0.5,0.25,0.25]],
          "walls": [[-0.5,-1,-0.5,0.5],[0.5,-1,0.5,0.5],[-0.5,0.5,0.5,0.5]]
        }}},
        "cells": [["00","00","00"],["00","00","00"],["00","00","00"]],
        "models": [{"asset": "transport", "xCell": 1.5, "yCell": 1.5,
                    "yawDegrees": 90, "scaleCells": 0.5, "collision": true}]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    ASSERT_EQ(1u, map.getModels().size());
    ASSERT_TRUE(map.getModels().front().mesh->walkway.has_value());

    const auto* transport = map.getModels().front().mesh.get();
    const WorldModelMesh* support = nullptr;
    EXPECT_NEAR(12.0, map.groundHeightAt(96, 96, &support), 1e-6);
    EXPECT_EQ(transport, support);
    EXPECT_NEAR(8.0, map.groundHeightAt(120, 96, &support), 1e-6);
    EXPECT_EQ(transport, support);
    EXPECT_NEAR(4.0, map.groundHeightAt(128, 96, &support), 1e-6);
    EXPECT_EQ(transport, support);
    EXPECT_NEAR(4.0, map.groundHeightAt(144, 96, &support), 1e-6);
    EXPECT_EQ(nullptr, support);
    EXPECT_FALSE(map.blocksMovement({ 96, 96 }, { 144, 96 }, 8));
    EXPECT_FALSE(map.blocksMovement({ 144, 96 }, { 96, 96 }, 8));
    EXPECT_TRUE(map.blocksMovement({ 96, 96 }, { 96, 128 }, 8));
    EXPECT_TRUE(map.blocksMovement({ 96, 128 }, { 96, 96 }, 8));
    EXPECT_TRUE(map.blocksMovement({ 120, 96 }, { 120, 128 }, 8));
    EXPECT_TRUE(map.blocksMovement({ 96, 96 }, { 64, 96 }, 8));
}

TEST(WorldMeshBuilderTests, DrawsStairsInsideTheirSlopeAndClosesTheirSides)
{
    // Up to the east: two cells of stairs side by side, then a landing. The rest is the ground.
    const auto world = [](int steps) {
        return R"({
            "format": "nurcade.world", "version": 3,
            "grid": {"columns": 4, "rows": 4, "cellWidth": 128, "cellDepth": 128, "defaultWallHeight": 128},
            "textures": {"01": {"file": "ground.png"}, "02": {"file": "stairs.png"}, "03": {"file": "landing.png"}},
            "blocks": {
                "00": {"floor": {"texture": "01", "height": 0}},
                "01": {"floor": {"texture": "02", "height": 0}, "ramp": {"uphill": "east", "rise": 128, "steps": )"
            + std::to_string(steps) + R"(}},
                "02": {"floor": {"texture": "03", "height": 128}}
            },
            "cells": [["00","00","00","00"], ["00","01","02","00"], ["00","01","02","00"], ["00","00","00","00"]]
        })";
    };
    WorldMap map;
    ASSERT_FALSE(WorldJsonLoader{}.loadFromString(world(65), map).success);
    ASSERT_FALSE(WorldJsonLoader{}.loadFromString(world(-1), map).success);
    const auto loaded = WorldJsonLoader{}.loadFromString(world(4), map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    const auto mesh = WorldMeshBuilder{}.build(map);

    int treads = 0, risers = 0, sides = 0;
    float lowest = 1000, highest = -1000, landingBottom = 1000;
    for (const auto& quad : mesh.surfaces) {
        std::array<WorldMeshVertex, 4> corner;
        constexpr std::array<std::size_t, 4> order{ 0, 1, 2, 5 };
        for (std::size_t i = 0; i < corner.size(); ++i) corner[i] = mesh.vertices[mesh.indices[quad.firstIndex + order[i]]];
        if (quad.textureKey == 0x03) {
            if (corner[0].x == 256 && corner[1].x == 256) landingBottom = std::min(corner[0].y, corner[1].y);
        }
        if (quad.textureKey != 0x02) continue;
        const bool flat = corner[0].y == corner[2].y, across = corner[0].x == corner[1].x;
        ++(flat ? treads : across ? risers : sides);
        for (const auto& vertex : corner) {
            lowest = std::min(lowest, vertex.y);
            highest = std::max(highest, vertex.y);
            if (flat) {
                EXPECT_LE(std::abs(vertex.y - (vertex.x - 128)), 16) << "Half a step from the slope, at most.";
            }
        }
        // The front of every quad looks up, west or away from the stairs.
        const auto ax = corner[1].x - corner[0].x, ay = corner[1].y - corner[0].y, az = corner[1].z - corner[0].z;
        const auto bx = corner[2].x - corner[0].x, by = corner[2].y - corner[0].y, bz = corner[2].z - corner[0].z;
        const auto nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
        if (flat) {
            EXPECT_GT(ny, 0);
        } else if (across) {
            EXPECT_LT(nx, 0);
        } else {
            EXPECT_GT(nz * (corner[0].z - 256), 0);
        }
    }
    EXPECT_EQ(8, treads);
    EXPECT_EQ(8, risers);
    EXPECT_EQ(8, sides) << "Nothing between the two cells of the stairs.";
    EXPECT_EQ(0, lowest);
    EXPECT_EQ(112, highest);
    EXPECT_EQ(112, landingBottom) << "The landing closes the last half step.";

    // They are climbed like a slope.
    EXPECT_FALSE(map.blocksMovement({ 64, 192 }, { 320, 192 }, 16));
    EXPECT_FALSE(map.blocksMovement({ 320, 192 }, { 64, 192 }, 16));
    EXPECT_DOUBLE_EQ(64, map.groundHeightAt(192, 192));
}

TEST(WorldMeshBuilderTests, RaisedFloorsHideAndProtectWhatIsBehindThem)
{
    // A rampart one storey high with a parapet along its east side. The ramp only makes the level a raised one.
    constexpr auto world = R"({
        "format": "nurcade.world", "version": 3,
        "grid": {"columns": 7, "rows": 3, "cellWidth": 128, "cellDepth": 128, "defaultWallHeight": 128},
        "textures": {"01": {"file": "ground.png"}, "02": {"file": "wall.png"}},
        "blocks": {
            "00": {"floor": {"texture": "01", "height": 0}},
            "01": {"floor": {"texture": "01", "height": 0}, "ramp": {"uphill": "east", "rise": 128}},
            "02": {"floor": {"texture": "01", "height": 128, "sideTexture": "02"}},
            "03": {"floor": {"texture": "01", "height": 128}, "walls": [{"texture": "02", "bottom": 128, "top": 160,
                "collision": true, "footprint": {"minX": 0.9, "minZ": 0, "maxX": 1, "maxZ": 1}}]}
        },
        "cells": [["00","00","00","02","03","00","00"], ["00","00","01","02","03","00","00"], ["00","00","00","02","03","00","00"]]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    EXPECT_NE(nullptr, findQuad(WorldMeshBuilder{}.build(map), 0x02)) << "The side of the rampart has its own image.";
    const WorldMap::Point2d west{ 64, 64 }, top{ 448, 64 }, edge{ 600, 64 }, east{ 800, 64 };

    EXPECT_TRUE(map.blocksAttack(west, east)) << "Through the rampart.";
    EXPECT_TRUE(map.blocksLineOfSight(west, east));
    EXPECT_TRUE(map.blocksAttack(top, { 660, 64 })) << "The foot of the wall is hidden from the middle of it.";
    EXPECT_FALSE(map.blocksAttack(edge, east)) << "From the edge, over the parapet.";
    EXPECT_FALSE(map.blocksAttack(east, edge));
    EXPECT_TRUE(map.blocksShot(edge, east, 150, 100)) << "Into the parapet.";
    EXPECT_FALSE(map.blocksShot(edge, east, 190, 180)) << "Above it.";
    EXPECT_TRUE(map.blocksMovement({ 580, 64 }, { 660, 64 }, 16)) << "Nobody falls over the parapet.";
    EXPECT_FALSE(map.blocksMovement({ 440, 64 }, { 560, 64 }, 16));
    EXPECT_FALSE(map.blocksMovement({ 700, 64 }, { 860, 64 }, 16));
    EXPECT_FALSE(map.blocksMovement({ 440, 64 }, { 330, 64 }, 16)) << "The other side has no parapet.";
}

TEST(WorldMeshBuilderTests, ResolvesFootstepMaterialFromFloorTextureAndOverrides)
{
    std::string world = R"({
        "format": "nurcade.world", "version": 2,
        "grid": {"columns": 7, "rows": 1, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
        "textures": {
            "01": {"file": "textures/lab_grate.png"}, "02": {"file": "textures/museum_mosaic.png"},
            "03": {"file": "textures/wood/oak_planks.png"}, "04": {"file": "textures/unknown.png"}
        },
        "blocks": {
            "01": {"floor": {"texture": "01"}},
            "02": {"floor": {"texture": "02", "footstepMaterial": "auto"}},
            "03": {"floor": {"texture": "03"}},
            "04": {"floor": {"texture": "04"}},
            "05": {"floor": {"texture": "01", "footstepMaterial": "wood"}},
            "06": {"floor": {"texture": "02", "footstepMaterial": "silent"}},
            "07": {"legacyPackedCell": "0000000000010000"}
        },
        "cells": [["01","02","03","04","05","06","07"]]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    using nu::rcade::FootstepMaterial;
    EXPECT_EQ(FootstepMaterial::Metal, map.floorFootstepMaterialAt(32, 32));
    EXPECT_EQ(FootstepMaterial::Tile, map.floorFootstepMaterialAt(96, 32));
    EXPECT_EQ(FootstepMaterial::Wood, map.floorFootstepMaterialAt(160, 32));
    EXPECT_EQ(FootstepMaterial::Stone, map.floorFootstepMaterialAt(224, 32));
    EXPECT_EQ(FootstepMaterial::Wood, map.floorFootstepMaterialAt(288, 32));
    EXPECT_EQ(FootstepMaterial::Silent, map.floorFootstepMaterialAt(352, 32));
    EXPECT_EQ(FootstepMaterial::Metal, map.floorFootstepMaterialAt(416, 32));

    const auto invalid = world.find("\"silent\"");
    ASSERT_NE(std::string::npos, invalid);
    world.replace(invalid, sizeof("\"silent\"") - 1, "\"unknown\"");
    EXPECT_FALSE(WorldJsonLoader{}.loadFromString(world, map).success);
}

TEST(WorldMeshBuilderTests, BuildsACappedDecorativeColumnOnTheFloor)
{
    const std::string world = R"({
        "format": "nurcade.world",
        "version": 3,
        "grid": {"columns": 2, "rows": 1, "cellWidth": 64, "cellDepth": 96, "defaultWallHeight": 96},
        "textures": {"01": {"file": "floor.png"},"02": {"file": "stone.png"}},
        "blocks": {"00": {"floor": {"texture": "01", "height": 16}}},
        "cells": [["00", "00"]],
        "columns": [{"xCell": 1.25, "yCell": 0.5, "radius": 12, "height": 40, "texture": "02"}]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    ASSERT_EQ(1u, map.getColumns().size());
    EXPECT_FALSE(map.isSolidAtWorld(80, 48));

    const auto mesh = WorldMeshBuilder{}.build(map);
    ASSERT_EQ(4u, mesh.surfaces.size());
    const auto& sides = mesh.surfaces[2];
    const auto& caps = mesh.surfaces[3];
    EXPECT_EQ(0x02, sides.textureKey);
    EXPECT_EQ(0x02, caps.textureKey);
    EXPECT_EQ(24u * 6, sides.indexCount);
    EXPECT_EQ(24u * 6, caps.indexCount);
    expectVertex(mesh, sides, 0, { 92, 16, 48, 1, 1 });
    expectVertex(mesh, sides, 1, { 92, 56, 48, 1, 0 });
    expectVertex(mesh, sides, sides.indexCount - 1, { 92, 16, 48, 0, 1 });
    expectVertex(mesh, caps, 0, { 80, 56, 48, 0.5f, 0.5f });
    expectVertex(mesh, caps, caps.indexCount / 2, { 80, 16, 48, 0.5f, 0.5f });

    ASSERT_TRUE(WorldJsonLoader{}.loadFromString(opaqueRoom::kWorld, map).success);
    EXPECT_TRUE(map.getColumns().empty());
}

TEST(WorldMeshBuilderTests, SweepsActorFootprintsAgainstOptionalObjectCollision)
{
    std::string world = R"({
        "format": "nurcade.world",
        "version": 3,
        "grid": {"columns": 8, "rows": 8, "cellWidth": 100, "cellDepth": 100, "defaultWallHeight": 100},
        "textures": {"01": {"file": "object.png"}},
        "blocks": {"00": {}},
        "cells": [
          ["00","00","00","00","00","00","00","00"],
          ["00","00","00","00","00","00","00","00"],
          ["00","00","00","00","00","00","00","00"],
          ["00","00","00","00","00","00","00","00"],
          ["00","00","00","00","00","00","00","00"],
          ["00","00","00","00","00","00","00","00"],
          ["00","00","00","00","00","00","00","00"],
          ["00","00","00","00","00","00","00","00"]
        ],
        "columns": [{"xCell": 2.5, "yCell": 2.5, "radius": 25, "height": 80,
                     "texture": "01", "collision": true}],
        "modelAssets": {"panel": {"texture": "01", "vertices": [
          [-0.8,0,-0.15,0,1,0,0,0], [0.8,0,-0.15,0,1,0,1,0],
          [-0.8,1,0.15,0,1,0,0,1], [0.8,1,0.15,0,1,0,1,1]
        ], "indices": [0,1,2,2,1,3]}},
        "models": [{"asset": "panel", "xCell": 5, "yCell": 5, "yawDegrees": 90,
                    "scaleCells": 1, "collision": true}]
    })";
    WorldMap map;
    const auto solid = WorldJsonLoader{}.loadFromString(world, map);
    ASSERT_TRUE(solid.success) << ::testing::PrintToString(solid.errors);

    EXPECT_TRUE(map.blocksMovement({ 180, 250 }, { 320, 250 }, 10));
    EXPECT_TRUE(map.blocksMovement({ 320, 250 }, { 180, 250 }, 10));
    EXPECT_TRUE(map.blocksMovement({ 180, 216 }, { 320, 216 }, 10));
    EXPECT_FALSE(map.blocksMovement({ 180, 214 }, { 320, 214 }, 10));
    EXPECT_FALSE(map.blocksMovement({ 215, 250 }, { 180, 250 }, 10));

    // At 90 degrees the long dimension spans y=420..580 instead of x=420..580.
    EXPECT_TRUE(map.blocksMovement({ 450, 575 }, { 550, 575 }, 10));
    EXPECT_TRUE(map.blocksMovement({ 550, 575 }, { 450, 575 }, 10));
    EXPECT_FALSE(map.blocksMovement({ 450, 594 }, { 550, 594 }, 10));
    EXPECT_FALSE(map.blocksMovement({ 460, 400 }, { 460, 600 }, 10));
    EXPECT_TRUE(map.blocksMovement({ 477, 500 }, { 550, 500 }, 10));
    EXPECT_FALSE(map.blocksMovement({ 477, 500 }, { 450, 500 }, 10));
    EXPECT_FALSE(map.blocksMovement({ 500, 500 }, { 550, 500 }, 10));
    EXPECT_FALSE(map.blocksLineOfSight({ 180, 250 }, { 320, 250 }));
    EXPECT_FALSE(map.blocksLineOfSight({ 450, 575 }, { 550, 575 }));

    const std::string flag = R"(, "collision": true)";
    for (auto position = world.find(flag); position != std::string::npos; position = world.find(flag, position)) {
        world.erase(position, flag.size());
    }
    const auto passable = WorldJsonLoader{}.loadFromString(world, map);
    ASSERT_TRUE(passable.success) << ::testing::PrintToString(passable.errors);
    EXPECT_FALSE(map.blocksMovement({ 180, 250 }, { 320, 250 }, 10));
    EXPECT_FALSE(map.blocksMovement({ 450, 575 }, { 550, 575 }, 10));
}

TEST(WorldMeshBuilderTests, BuildsDecorativeSegmentsOnBothSidesWithoutCollision)
{
    const std::string world = R"({
        "format": "nurcade.world",
        "version": 3,
        "grid": {"columns": 2, "rows": 2, "cellWidth": 64, "cellDepth": 96, "defaultWallHeight": 96},
        "textures": {"01": {"file": "wall.png"}},
        "blocks": {
            "00": {},
            "01": {"wallSegments": [
                {"from": [0.25, 0.25], "to": [0.75, 0.75], "bottom": 4, "top": 80, "texture": "01"}
            ]}
        },
        "cells": [["00", "00"], ["00", "01"]]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map);
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    EXPECT_EQ(3, loaded.version);
    EXPECT_FALSE(map.isSolidAtWorld(96, 144));

    const auto mesh = WorldMeshBuilder{}.build(map);
    ASSERT_EQ(2u, mesh.surfaces.size());
    EXPECT_EQ(0x01, mesh.surfaces[0].textureKey);
    EXPECT_FALSE(mesh.surfaces[0].cutout);
    expectVertex(mesh, mesh.surfaces[0], 0, { 80, 4, 120, 0, 1 });
    expectVertex(mesh, mesh.surfaces[0], 1, { 112, 4, 168, 1, 1 });
    expectVertex(mesh, mesh.surfaces[0], 2, { 112, 80, 168, 1, 0 });
    expectVertex(mesh, mesh.surfaces[1], 0, { 80, 4, 120, 0, 1 });
    expectVertex(mesh, mesh.surfaces[1], 1, { 80, 80, 120, 0, 0 });
    expectVertex(mesh, mesh.surfaces[1], 2, { 112, 80, 168, 1, 0 });

    // A round wall shows a part of the image on each piece.
    auto part = world;
    part.insert(part.find("\"bottom\""), "\"u\": [0.5, 1.25], \"v\": [-1, 1], ");
    WorldMap round;
    ASSERT_TRUE(WorldJsonLoader{}.loadFromString(part, round).success);
    const auto pieces = WorldMeshBuilder{}.build(round);
    expectVertex(pieces, pieces.surfaces[0], 0, { 80, 4, 120, 0.5f, 1 });
    expectVertex(pieces, pieces.surfaces[0], 2, { 112, 80, 168, 1.25f, -1 });
    part.replace(part.find("[0.5, 1.25]"), 11, "[0.5]");
    EXPECT_FALSE(WorldJsonLoader{}.loadFromString(part, round).success);

    auto invalidWorld = world;
    invalidWorld.replace(invalidWorld.find("\"version\": 3"), 12, "\"version\": 2");
    EXPECT_FALSE(WorldJsonLoader{}.loadFromString(invalidWorld, map).success);
    invalidWorld = world;
    invalidWorld.insert(invalidWorld.find("\"bottom\""), "\"collision\": \"yes\", ");
    EXPECT_FALSE(WorldJsonLoader{}.loadFromString(invalidWorld, map).success);
}

TEST(WorldMeshBuilderTests, SolidSegmentBlocksSweptMovementAndSightFromBothSides)
{
    WorldMap map;
    const Cell cells[]{ 0, 0, 0, 0 };
    ASSERT_TRUE(map.setCells(cells, 2, 2));
    map.resizeCell(64, 96);
    nu::rcade::BlockDefinition block;
    block.wallSegments.push_back({ { 0.25f, 0.25f }, { 0.75f, 0.75f }, 0, 96, 0x01, true });
    map.setBlockDefinition(1, block);
    map.setBlockId(1, 1, 1);

    const WorldMap::Point2d west{ 70, 144 };
    const WorldMap::Point2d east{ 120, 144 };
    EXPECT_TRUE(map.solidWallSegmentBlocks(west, east));
    EXPECT_TRUE(map.solidWallSegmentBlocks(east, west));
    EXPECT_FALSE(map.solidWallSegmentBlocks(west, { 85, 144 }));
    EXPECT_FALSE(map.solidWallSegmentBlocks(east, { 110, 144 }));
    EXPECT_FALSE(map.solidWallSegmentBlocks({ 70, 105 }, { 120, 105 }, 8));
    EXPECT_FALSE(map.solidWallSegmentBlocks({ 100, 145 }, { 120, 145 }, 8));
    EXPECT_TRUE(map.solidWallSegmentBlocks({ 100, 145 }, { 92, 145 }, 8));

    // The path clears the tip, but an actor's footprint clips it.
    EXPECT_FALSE(map.solidWallSegmentBlocks({ 70, 115 }, { 120, 115 }));
    EXPECT_TRUE(map.solidWallSegmentBlocks({ 70, 115 }, { 120, 115 }, 8));

    Player player(70, 144, 60, 160, 120);
    player.setAlpha(-player.degHalfVisual());
    player.moveTo(50, map, 0);
    EXPECT_EQ(west, player.getPosition());
    player.setPos(east);
    player.moveTo(-50, map, 0);
    EXPECT_EQ(east, player.getPosition());

    SpriteCollection sprites;
    Sprite sprite;
    sprite.x = west.first;
    sprite.y = west.second;
    sprite.collisionRadius = 8;
    const auto index = sprites.add(sprite);
    EXPECT_FALSE(sprites.move(index, 50, 0, map));
    std::vector<SpriteActor> actors(1);
    actors[0].spriteIndex = index;
    actors[0].chasePlayer = true;
    actors[0].detectionRadiusCells = 3;
    actors[0].stoppingDistanceCells = 0;
    actors[0].speedCellsPerSecond = 1;
    ActorSystem{}.update(player, sprites, map, actors, 0.1);
    EXPECT_EQ(ActorState::Idle, actors[0].state);

    block.wallSegments.front().bottom = 96;
    map.setBlockDefinition(1, block);
    EXPECT_FALSE(map.solidWallSegmentBlocks(west, east)) << "It is above the actors, like the wall over a door.";

    block.wallSegments.front().bottom = 0;
    block.wallSegments.front().collision = false;
    map.setBlockDefinition(1, block);
    EXPECT_FALSE(map.solidWallSegmentBlocks(west, east));
    ActorSystem{}.update(player, sprites, map, actors, 0.1);
    EXPECT_EQ(ActorState::Chasing, actors[0].state);
    player.moveTo(-50, map, 0);
    EXPECT_NEAR(west.first, player.getX(), 1e-9);
    EXPECT_NEAR(west.second, player.getY(), 1e-9);
}

TEST(WorldMeshBuilderTests, HonorsWallHeightsAndMarksCutouts)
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
    WallSpan perforated{ 0x03, 0, 96, WallSpanKind::Transparent, false };
    perforated.facesEnabled.fill(false);
    perforated.facesEnabled[static_cast<std::size_t>(WallFace::North)] = true;
    perforated.interiorTextureKey = 0x04;
    block.walls.push_back(perforated);
    map.setBlockDefinition(1, block);
    map.setBlockId(0, 0, 1);

    const auto mesh = WorldMeshBuilder{}.build(map);
    ASSERT_EQ(5u, mesh.surfaces.size());
    const auto* cutoutQuad = findQuad(mesh, 0x03);
    ASSERT_NE(nullptr, cutoutQuad);
    EXPECT_TRUE(cutoutQuad->cutout);
    expectVertex(mesh, *cutoutQuad, 0, { 64, 0, 0, 0, 1 });
    expectVertex(mesh, *cutoutQuad, 1, { 0, 0, 0, 1, 1 });
    const auto* interior = findQuad(mesh, 0x04);
    ASSERT_NE(nullptr, interior);
    EXPECT_TRUE(interior->cutout);
    expectVertex(mesh, *interior, 0, { 64, 0, 0, 1, 1 });
    expectVertex(mesh, *interior, 1, { 64, 96, 0, 1, 0 });
    expectVertex(mesh, *interior, 2, { 0, 96, 0, 0, 0 });
    EXPECT_EQ(nullptr, findQuad(mesh, MapCell::TRANSPARENT_TEXTURE_KEY));

    const auto* southFace = findQuad(mesh, 0x02);
    ASSERT_NE(nullptr, southFace);
    EXPECT_FALSE(southFace->cutout);
    expectVertex(mesh, *southFace, 0, { 0, 12, 96, 0, 1 });
    expectVertex(mesh, *southFace, 1, { 64, 12, 96, 1, 1 });
    expectVertex(mesh, *southFace, 2, { 64, 72, 96, 1, 0 });

    const auto* westFace = findQuad(mesh, 0x01);
    ASSERT_NE(nullptr, westFace);
    expectVertex(mesh, *westFace, 0, { 0, 12, 0, 0, 1 });
    expectVertex(mesh, *westFace, 2, { 0, 72, 96, 1, 0 });
}

TEST(WorldMeshBuilderTests, CapsOnlyExposedSolidUndersides)
{
    using namespace nu::rcade;

    WorldMap map;
    const Cell cells[]{ 0, 0, 0 };
    ASSERT_TRUE(map.setCells(cells, 1, 3));
    map.resizeCell(64, 64);

    BlockDefinition raised;
    raised.walls.emplace_back(0x01, 64, 128, WallSpanKind::Solid, true);
    map.setBlockDefinition(1, raised);

    auto stacked = raised;
    stacked.walls.emplace_back(0x02, 0, 64, WallSpanKind::Solid, true);
    map.setBlockDefinition(2, stacked);

    auto withCeiling = raised;
    withCeiling.ceiling = { 0x03, 64, true };
    map.setBlockDefinition(3, withCeiling);

    map.setBlockId(0, 0, 1);
    map.setBlockId(0, 1, 2);
    map.setBlockId(0, 2, 3);

    const auto mesh = WorldMeshBuilder{}.build(map);
    const auto isUnderside = [&](const WorldMeshSurface& quad) {
        return quad.textureKey == 0x01
            && mesh.vertices[mesh.indices[quad.firstIndex]].y == 64
            && mesh.vertices[mesh.indices[quad.firstIndex + 2]].y == 64;
    };
    ASSERT_EQ(1, std::count_if(mesh.surfaces.begin(), mesh.surfaces.end(), isUnderside));
    const auto underside = std::find_if(mesh.surfaces.begin(), mesh.surfaces.end(), isUnderside);
    expectVertex(mesh, *underside, 0, { 0, 64, 0, 0, 0 });
    expectVertex(mesh, *underside, 1, { 64, 64, 0, 1, 0 });
    expectVertex(mesh, *underside, 2, { 64, 64, 64, 1, 1 });
    ASSERT_NE(nullptr, findQuad(mesh, 0x03));
}

TEST(WorldMeshBuilderTests, RetainsDoorFacesForRuntimeMaterials)
{
    using namespace nu::rcade;

    WorldMap map;
    const Cell cells[]{ 0, 0 };
    ASSERT_TRUE(map.setCells(cells, 1, 2));
    map.resizeCell(64, 64);

    BlockDefinition door;
    door.door.enabled = true;
    door.door.animationTextureKeys = { 0x01, MapCell::TRANSPARENT_TEXTURE_KEY };
    WallSpan span{ MapCell::TRANSPARENT_TEXTURE_KEY, 0, 64, WallSpanKind::Transparent, true };
    span.facesEnabled.fill(false);
    span.facesEnabled[static_cast<std::size_t>(WallFace::West)] = true;
    span.interiorTextureKey = 0x03;
    door.walls.push_back(span);
    map.setBlockDefinition(1, door);
    map.setBlockId(0, 1, 1);

    const auto mesh = WorldMeshBuilder{}.build(map);
    ASSERT_EQ(2u, mesh.surfaces.size());
    const auto& outside = mesh.surfaces[0];
    const auto& inside = mesh.surfaces[1];
    ASSERT_TRUE(outside.wallFace);
    ASSERT_TRUE(inside.wallFace);
    EXPECT_EQ(outside.textureKey, MapCell::TRANSPARENT_TEXTURE_KEY);
    EXPECT_EQ(outside.wallFace->row, 0);
    EXPECT_EQ(outside.wallFace->column, 1);
    EXPECT_EQ(outside.wallFace->spanIndex, 0u);
    EXPECT_EQ(outside.wallFace->face, WallFace::West);
    EXPECT_FALSE(outside.wallFace->interior);
    EXPECT_TRUE(outside.wallFace->door);
    EXPECT_EQ(inside.textureKey, 0x03);
    EXPECT_EQ(inside.wallFace->face, WallFace::West);
    EXPECT_TRUE(inside.wallFace->interior);
}

TEST(WorldMeshBuilderTests, LoadsRiggedActorsAndBlendsTheirPoses)
{
    auto world = nlohmann::json::parse(R"({
        "format": "nurcade.world",
        "version": 3,
        "grid": {"columns": 1, "rows": 1, "cellWidth": 128, "cellDepth": 128, "defaultWallHeight": 128},
        "textures": {"01":{"file":"base.png"},"02":{"file":"glow.png"}},
        "blocks": {"00":{"name":"empty"}},
        "cells": [["00"]],
        "modelAssets": {
            "robot": {"texture":"01","material":{"emissiveTexture":"02"},
                "vertices":[[0,0,0,0,0,1,0,0],[1,0,0,0,0,1,1,0],[0,1,0,0,0,1,0,1]],"indices":[0,1,2]}
        },
        "spriteModels": {"drone":{"asset":"robot","hover":{"elevation":0.1,"amplitude":0.02,"seconds":3,"turnSeconds":5},"rig":{
            "weapon":[1],
            "skin":[[0,0,0,0,1,0,0,0],[0,1,0,0,2,2,0,0],[1,0,0,0,1,0,0,0]],
            "clips":{
                "idle":{"seconds":1,"frames":[[[1,0,0,0,1,0,0,0,1,0,0,0],[0,0,0,0,0,0,0,0,0,0,0,0]]]},
                "attack":{"seconds":2,"loop":false,"frames":[
                    [[1,0,0,0,1,0,0,0,1,0,0,0],[0,0,0,0,0,0,0,0,0,0,0,0]],
                    [[1,0,0,0,1,0,0,0,1,4,0,0],[1,0,0,0,1,0,0,0,1,0,0,0]]]}
            }
        }}}
    })");
    WorldMap map;
    WorldJsonLoader loader;
    const auto loaded = loader.loadFromString(world.dump(), map);
    ASSERT_TRUE(loaded.success) << (loaded.errors.empty() ? "" : loaded.errors.front());
    Sprite sprite;
    sprite.model = map.spriteModel("drone");
    ASSERT_NE(nullptr, sprite.model);
    ASSERT_TRUE(sprite.model->rig && sprite.model->hover);
    EXPECT_FLOAT_EQ(5.0f, sprite.model->hover->turnSeconds);
    EXPECT_FLOAT_EQ(0.5f, sprite.model->rig->influences[1].weights[0]);
    EXPECT_TRUE(map.usesModelTexture(0x02));

    const auto& rig = *sprite.model->rig;
    EXPECT_FLOAT_EQ(2.0f, rig.pose("attack", 1.0)[0][9]);
    EXPECT_FLOAT_EQ(4.0f, rig.pose("attack", 99.0)[0][9]); // A clip that does not loop holds its last frame.
    EXPECT_EQ(SpriteModelRig::Bone{}, rig.pose("attack", 1.0)[1]); // A hidden part does not grow into view.
    EXPECT_FLOAT_EQ(0.0f, rig.pose("walk", 0.3)[0][9]); // Missing clips use "idle".

    sprite.animations.emplace_back("attack", DirectionalSpriteFrames{}, std::vector<DirectionalSpriteFrames>{}, 100.0, true);
    sprite.animations.emplace_back("idle", DirectionalSpriteFrames{}, std::vector<DirectionalSpriteFrames>{}, 100.0, true);
    ASSERT_TRUE(sprite.setAnimation("attack"));
    sprite.advanceAnimation(2.0);
    EXPECT_NE(SpriteModelRig::Bone{}, sprite.modelPose()[1]);
    sprite.weaponTaken = true;
    EXPECT_EQ(SpriteModelRig::Bone{}, sprite.modelPose()[1]);
    EXPECT_FLOAT_EQ(4.0f, sprite.modelPose()[0][9]);
    sprite.weaponTaken = false;
    ASSERT_TRUE(sprite.setAnimation("idle"));
    EXPECT_FLOAT_EQ(4.0f, sprite.modelPose()[0][9]);
    sprite.advanceAnimation(0.07);
    EXPECT_NEAR(2.0f, sprite.modelPose()[0][9], 0.001);
    sprite.advanceAnimation(1.0);
    EXPECT_FLOAT_EQ(0.0f, sprite.modelPose()[0][9]);

    // Crossing zero takes the short way around.
    sprite.modelFacingRadians = 0.1;
    sprite.facingRadians = 2.0 * std::numbers::pi - 0.1;
    sprite.advanceModelMotion(0.01);
    EXPECT_LT(*sprite.modelFacingRadians, 0.1);
    EXPECT_GT(*sprite.modelFacingRadians, -0.1);
    sprite.advanceModelMotion(1.0);
    EXPECT_NEAR(-0.1, *sprite.modelFacingRadians, 0.0001);

    // The torso turns over still hips, and a walk below time zero plays backwards.
    SpriteModelRig body;
    const SpriteModelRig::Bone still{ 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
    body.clips["idle"].frames = { { still, still } };
    auto stepped = still;
    stepped[9] = 4.0f;
    body.clips["walk"].frames = { { still, still }, { stepped, still } };
    EXPECT_FLOAT_EQ(3.0f, body.pose("walk", -0.25)[0][9]);
    auto turned = body.pose("idle", 0.0);
    SpriteModelRig::turn(turned, { 0, { 0, 1, 0 }, { 1 } }, std::numbers::pi_v<float> / 2.0f, 0.0f, 0.0f);
    EXPECT_EQ(still, turned[0]);
    const auto chest = SpriteModelRig::transform(turned[1], { 0, 1, 2 });
    EXPECT_NEAR(-2.0f, chest[0], 1e-5f);
    EXPECT_NEAR(1.0f, chest[1], 1e-5f);
    EXPECT_NEAR(0.0f, chest[2], 1e-5f);

    auto audible = world;
    auto& drone = audible["spriteModels"]["drone"];
    drone["rig"]["clips"]["walk"] = drone["rig"]["clips"]["attack"];
    drone["walkSounds"] = { { { "frame", 0 }, { "file", "step.ogg" } } };
    drone["sounds"] = { { "voice", { { { "file", "a.ogg" }, { "volume", 40 } }, { { "file", "b.ogg" } } } } };
    ASSERT_TRUE(loader.loadFromString(audible.dump(), map).success);
    const auto& voices = map.spriteModel("drone")->sounds.at("voice");
    ASSERT_EQ(2u, voices.size());
    EXPECT_EQ(40, voices[0].volume);
    EXPECT_EQ("b.ogg", voices[1].file);
    EXPECT_EQ(100, voices[1].volume);
    drone["walkSounds"][0]["frame"] = 1; // The last pose already belongs to the next cycle.
    EXPECT_FALSE(loader.loadFromString(audible.dump(), map).success);
    drone["walkSounds"][0]["frame"] = 0;
    drone["sounds"]["song"] = drone["sounds"]["voice"];
    EXPECT_FALSE(loader.loadFromString(audible.dump(), map).success);

    auto invalid = world;
    invalid["spriteModels"]["drone"]["rig"]["skin"][0][0] = 7;
    EXPECT_FALSE(loader.loadFromString(invalid.dump(), map).success);
    invalid = world;
    invalid["spriteModels"]["drone"]["rig"]["skin"].erase(0);
    EXPECT_FALSE(loader.loadFromString(invalid.dump(), map).success);
    invalid = world;
    invalid["spriteModels"]["drone"]["rig"]["clips"].erase("idle");
    EXPECT_FALSE(loader.loadFromString(invalid.dump(), map).success);
}

TEST(WorldMeshBuilderTests, LoadsAnimatedActorPosesAndTheirTextures)
{
    constexpr auto world = R"({
        "format": "nurcade.world",
        "version": 3,
        "grid": {"columns": 1, "rows": 1, "cellWidth": 128, "cellDepth": 128, "defaultWallHeight": 128},
        "textures": {"01":{"file":"base.png"},"02":{"file":"fallen.png"}},
        "blocks": {"00":{"name":"empty"}},
        "cells": [["00"]],
        "modelAssets": {
            "idle": {"texture":"01","vertices":[[0,0,0,0,0,1,0,0],[1,0,0,0,0,1,1,0],[0,1,0,0,0,1,0,1]],"indices":[0,1,2]},
            "fallen": {"texture":"02","vertices":[[0,0,0,0,1,0,0,0],[1,0,0,0,1,0,1,0],[0,0,1,0,1,0,0,1]],"indices":[0,1,2]}
        },
        "spriteModels": {"guard":{
            "asset":"idle",
            "animations":{"death":["idle","fallen"],"walk":["idle","fallen"]},
            "walkSounds":[{"frame":1,"file":"effects/servo.ogg","volume":45}]
        }}
    })";
    WorldMap map;
    WorldJsonLoader loader;
    const auto loaded = loader.loadFromString(world, map);
    ASSERT_TRUE(loaded.success) << (loaded.errors.empty() ? "" : loaded.errors.front());
    const auto model = map.spriteModel("guard");
    ASSERT_NE(nullptr, model);
    EXPECT_EQ(model->mesh.get(), model->meshForFrame("idle", 0));
    EXPECT_EQ(model->mesh.get(), model->meshForFrame("death", 0));
    EXPECT_EQ(0x02, model->meshForFrame("death", 3)->textureKey);
    EXPECT_TRUE(map.usesModelTexture(0x02));
    ASSERT_EQ(1u, model->walkSounds.size());
    EXPECT_EQ(1u, model->walkSounds.front().frame);
    EXPECT_EQ("effects/servo.ogg", model->walkSounds.front().file);
    EXPECT_EQ(45, model->walkSounds.front().volume);

    auto invalid = std::string(world);
    invalid.replace(invalid.find("\"idle\",\"fallen\""), std::string("\"idle\",\"fallen\"").size(), "42");
    EXPECT_FALSE(loader.loadFromString(invalid, map).success);

    auto invalidCue = std::string(world);
    invalidCue.replace(invalidCue.find("\"frame\":1"), std::string("\"frame\":1").size(), "\"frame\":2");
    EXPECT_FALSE(loader.loadFromString(invalidCue, map).success);
}

TEST(WorldMeshBuilderTests, DoorLeavesSwingAwayFromWhoeverPushesThem)
{
    const std::string world = R"({
        "format": "nurcade.world", "version": 3, "grid": {"columns": 1, "rows": 3, "cellWidth": 100, "cellDepth": 100},
        "textures": {"01": {"name": "stone"}},
        "modelAssets": {"leaf": {"texture": "01", "indices": [0, 1, 2], "vertices": [
            [0, 0, 0, 0, 0, 1, 0, 1], [1, 0, 0, 0, 0, 1, 1, 1], [1, 1, 0, 0, 0, 1, 1, 0]]}},
        "blocks": {"00": {}, "02": {"door": {"enabled": true, "openTimeSeconds": 1, "closeDelaySeconds": 0, "triggerDistanceCells": 0.8},
            "walls": [{"kind": "transparent", "texture": "01", "bottom": 0, "top": 100,
                "footprint": {"minX": 0, "maxX": 1, "minZ": 0.48, "maxZ": 0.52}}]}},
        "layers": [{"id": "hall", "cells": [["00"], ["02"], ["00"]], "models": [
            {"asset": "leaf", "xCell": 0.2, "yCell": 1.5, "swingDegrees": 88},
            {"asset": "leaf", "xCell": 0.5, "yCell": 2.5},
            {"asset": "leaf", "xCell": 0.9, "yCell": 2.1, "swingDegrees": -110, "swingsOneWay": true, "door": {"row": 1, "column": 0}}]}]
    })";
    WorldMap map;
    const auto loaded = WorldJsonLoader{}.loadFromString(world, map, "hall");
    ASSERT_TRUE(loaded.success) << ::testing::PrintToString(loaded.errors);
    const auto& leaf = map.getModels()[0];
    EXPECT_EQ(map.leafAngle(leaf), 0.0);
    map.updateDoors(50, 210, {}, 0.5);
    EXPECT_NEAR(map.leafAngle(leaf), 44.0, 1e-6);
    map.updateDoors(50, 210, {}, 1.0);
    EXPECT_NEAR(map.leafAngle(leaf), 88.0, 1e-6);
    // Who walks through does not turn it over.
    map.updateDoors(50, 100, {}, 0.1);
    EXPECT_NEAR(map.leafAngle(leaf), 88.0, 1e-6);
    map.updateDoors(50, 290, {}, 2.0);
    map.updateDoors(50, 290, { { 50, 90 } }, 1.0); // An actor from the north.
    EXPECT_NEAR(map.leafAngle(leaf), -88.0, 1e-6);
    EXPECT_EQ(map.leafAngle(map.getModels()[1]), 0.0);
    // The hinge of this one is outside the cell, and it turns to the same side for everybody.
    EXPECT_NEAR(map.leafAngle(map.getModels()[2]), -110.0, 1e-6);
    map.updateDoors(50, 290, {}, 2.0);
    map.updateDoors(50, 210, {}, 1.0);
    EXPECT_NEAR(map.leafAngle(map.getModels()[2]), -110.0, 1e-6);

    auto outside = world;
    outside.replace(outside.find("\"row\": 1"), 8, "\"row\": 9");
    EXPECT_FALSE(WorldJsonLoader{}.loadFromString(outside, map, "hall").success);
}

TEST(WorldMeshBuilderTests, ModelsMayBurn)
{
    const auto load = [](const std::string& flames, WorldMap& map) {
        return WorldJsonLoader{}.loadFromString(R"({
            "format": "nurcade.world", "version": 3,
            "grid": {"columns": 1, "rows": 1, "cellWidth": 64, "cellDepth": 64, "defaultWallHeight": 64},
            "textures": {"01": {"file": "floor.png"}},
            "blocks": {"00": {"floor": {"texture": "01"}}},
            "modelAssets": {"torch": {"texture": "01", "vertices": [
              [0,0,0,0,1,0,0,0], [1,0,0,0,1,0,1,0], [0,1,1,0,1,0,0,1]
            ], "indices": [0,1,2], "flames": )" + flames + R"(}},
            "layers": [{"id": "court", "cells": [["00"]], "models": [{"asset": "torch", "xCell": 0.5, "yCell": 0.5}]}]
        })", map, "court").success;
    };
    WorldMap map;
    ASSERT_TRUE(load(R"([{"base": [0, 1, 0], "tip": [0, 1.5, 0], "width": 0.2},
        {"base": [1, 0, 0], "tip": [1, 0.1, 0], "width": 0.02, "steady": true}])", map));
    const auto& flames = map.getModels().front().mesh->flames;
    ASSERT_EQ(flames.size(), 2u);
    EXPECT_FLOAT_EQ(flames[0].tip[1], 1.5f);
    EXPECT_FLOAT_EQ(flames[0].width, 0.2f);
    EXPECT_FALSE(flames[0].steady);
    EXPECT_TRUE(flames[1].steady);

    EXPECT_FALSE(load(R"([{"base": [0, 1, 0], "tip": [0, 1, 0], "width": 0.2}])", map)); // No height.
    EXPECT_FALSE(load(R"([{"base": [0, 1, 0], "tip": [0, 2, 0]}])", map)); // No width.
    EXPECT_FALSE(load(R"({"base": [0, 1, 0]})", map));
}
