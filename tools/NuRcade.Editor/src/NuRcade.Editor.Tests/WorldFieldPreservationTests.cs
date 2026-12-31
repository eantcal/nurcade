using System.Text.Json;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using NuRcade.Editor.Core;

namespace NuRcade.Editor.Tests;

/// <summary>Every field authored in a world must survive opening, saving and exporting it.</summary>
[TestClass]
public sealed class WorldFieldPreservationTests
{
    private const string World = """
        {
          "format": "nurcade.world", "version": 3, "name": "saved.world",
          "grid": { "columns": 1, "rows": 1, "cellWidth": 512, "cellDepth": 512, "defaultWallHeight": 640 },
          "playerStart": { "xCell": 0.5, "yCell": 0.5, "facingDegrees": 90 },
          "messageLog": { "enabled": true, "maxLines": 2 },
          "textures": {
            "01": { "name": "Old bricks", "file": "brick_diff_1k.jpg",
                    "surfaceMaterial": { "normalTexture": "02", "armTexture": "03", "repeat": 2 } },
            "02": { "name": "brick normals", "file": "brick_nor_gl_1k.jpg" },
            "03": { "name": "brick ARM", "file": "brick_arm_1k.jpg" },
            "04": { "name": "Blue panel", "file": "panel.png",
                    "wallMaterial": { "roughness": 0.55, "relief": 1.1, "panels": 4 } }
          },
          "modelAssets": {
            "Robot": {
              "texture": "04",
              "material": { "metallic": 0.4, "roughness": 0.6, "panoramaReflection": 0.2,
                            "metallicRoughnessTexture": "03", "normalTexture": "02", "emissiveTexture": "04",
                            "instruments": { "texture": "01", "displays": [ { "window": [0,0,8,8],
                              "layers": [ { "source": [0,0,4,4], "x": { "signal": "speed", "scale": 0.5 } } ] } ] } },
              "vertices": [[0,0,0,0,1,0,0,0],[1,0,0,0,1,0,1,0],[0,1,1,0,1,0,0,1]],
              "indices": [0,1,2],
              "falls": [ { "from": [0,0.8,0], "to": [0,0.1,0.2], "width": 0.3 } ]
            }
          },
          "spriteModels": { "robot": { "asset": "Robot", "scale": 0.5, "growSeconds": 1.5 } },
          "models": [ { "asset": "Robot", "xCell": 0.5, "yCell": 0.5, "yawDegrees": 15, "scaleCells": 0.8,
                        "elevationCells": 0.1, "collision": true, "backdrop": true, "swingDegrees": 88,
                        "swingsOneWay": true, "door": { "row": 0, "column": 0 }, "visibleCells": 12, "crush": { "asset": "Robot" },
                        "light": { "enabled": true, "color": "#FFDDA6", "rangeCells": 2.4, "intensity": 0.95, "heightFraction": 0.8 } } ],
          "blocks": {
            "00": { "name": "Empty",
                    "floor": { "texture": "01", "height": 0, "footstepMaterial": "tile",
                               "liquid": { "flowEast": 0.3, "flowSouth": 0.1, "damagePerSecond": 1.5 } },
                    "walls": [ { "kind": "solid", "texture": "04", "bottom": 0, "top": 640,
                                 "footprint": { "minX": 0, "minZ": 0.4, "maxX": 1, "maxZ": 0.6 } } ] }
          },
          "haze": { "color": "#8090A0", "startCells": 2, "fullCells": 30, "strength": 0.5 },
          "raisedFloors": true,
          "recordings": { "plan": { "title": "PLAN", "readable": 0.4, "pages": [ { "heading": "ONE", "text": "First." } ] } },
          "darkAreas": [ { "xCell": 0.1, "yCell": 0.2, "columns": 0.5, "rows": 0.6, "light": 0.05 } ],
          "cells": [["00"]]
        }
        """;

    [TestMethod]
    public void SavingAndExportingKeepEveryAuthoredField()
    {
        using var world = new TemporaryWorld();
        var package = Directory.CreateTempSubdirectory("nurcade-fields-");
        try {
            var editor = world.Open();
            Assert.IsTrue(editor.Textures.All(texture => texture.Status == "OK"));
            Assert.AreEqual("Old bricks", editor.Textures[0].Name);

            var saved = Path.Combine(world.Directory, "saved.world.json");
            editor.SaveWorldJsonTo(saved);
            AssertPreserved(World, File.ReadAllText(saved), compareValues: true);

            var export = EditorSceneExporter.Export(editor.Document!, Path.Combine(package.FullName, "demo.json"));
            AssertPreserved(World, File.ReadAllText(export.WorldPath), compareValues: false);
        }
        finally {
            package.Delete(recursive: true);
        }
    }

    [TestMethod]
    [DataRow("office.world.json")]
    [DataRow("annex.world.json")]
    [DataRow("research.world.json")]
    [DataRow("archives.world.json")]
    [DataRow("prison.world.json")]
    [DataRow("school.world.json")]
    [DataRow("hospital.world.json")]
    [DataRow("hangar.world.json")]
    public void SavingTheCoastalDemoKeepsEveryAuthoredField(string file)
    {
        var path = GeneratedWorld(file);
        var source = File.ReadAllText(path);
        Assert.IsTrue(WorldJsonDocumentService.TryParseAndValidate(source, out var world, out var errors),
            string.Join(Environment.NewLine, errors));
        var saved = LegacyWorldConverter.FromEditorMap(LegacyWorldConverter.ToEditorMap(world!, path), world!.Name);
        AssertPreserved(source, WorldJsonDocumentService.Serialize(saved), compareValues: true);
    }

    [TestMethod]
    [DataRow("\"texture\": \"01\", \"displays\"", "\"texture\": \"09\", \"displays\"")]
    [DataRow("\"texture\": \"01\", \"displays\"", "\"displays\"")]
    [DataRow("\"texture\": \"01\", \"displays\"", "\"texture\": 1, \"displays\"")]
    [DataRow("\"displays\": [", "\"displays\": [], \"other\": [")]
    [DataRow("\"emissiveTexture\": \"04\",", "")]
    public void InvalidInstrumentsAreReported(string valid, string invalid)
    {
        Assert.IsTrue(WorldJsonDocumentService.TryParseAndValidate(World, out _, out _));
        Assert.IsFalse(WorldJsonDocumentService.TryParseAndValidate(World.Replace(valid, invalid), out _, out var errors));
        StringAssert.Contains(string.Join(' ', errors), "PBR material");
    }

    [TestMethod]
    public void MovingArgineKeepsTheStationActorAndItsRig()
    {
        var path = GeneratedWorld("research.world.json");
        var source = File.ReadAllText(path);
        Assert.IsTrue(WorldJsonDocumentService.TryParseAndValidate(source, out var world, out var errors),
            string.Join(Environment.NewLine, errors));
        world!.ActiveLayer = "level_station";
        var map = LegacyWorldConverter.ToEditorMap(world, path);
        var guard = map.ActiveLayerSprites.Single(s => s.SpriteSet == "argine07");
        guard.XCell += 0.25;
        guard.FacingDegrees = 180;
        var saved = WorldJsonDocumentService.Serialize(LegacyWorldConverter.FromEditorMap(map, world.Name));
        Assert.IsTrue(WorldJsonDocumentService.TryParseAndValidate(saved, out var reopened, out errors),
            string.Join(Environment.NewLine, errors));
        var moved = LegacyWorldConverter.ToEditorMap(reopened!, path).ActiveLayerSprites.Single(s => s.SpriteSet == "argine07");
        Assert.AreEqual(3.75, moved.XCell);
        Assert.AreEqual(180.0, moved.FacingDegrees);
        using var before = JsonDocument.Parse(source);
        using var after = JsonDocument.Parse(saved);
        foreach (var (group, key) in new[] { ("spriteModels", "argine07"), ("modelAssets", "Argine 07") }) {
            AssertPreserved(before.RootElement.GetProperty(group).GetProperty(key).GetRawText(),
                after.RootElement.GetProperty(group).GetProperty(key).GetRawText(), compareValues: true);
        }
    }

    private static string GeneratedWorld(string file)
    {
        // The build generates this world, so a checkout that was never built has none.
        var root = Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, "../../../../../../.."));
        var path = new[] { "vs2026-x64", "vs2022-x64" }
            .Select(preset => Path.Combine(root, "out", "build", preset, "res", "worlds", "demo_embedded", file))
            .FirstOrDefault(File.Exists);
        if (path is null) {
            Assert.Inconclusive("Build the engine to generate the coastal demo.");
        }

        return path;
    }

    [TestMethod]
    public void MaterialPanelEditsAreSavedAndCanBeUndone()
    {
        using var world = new TemporaryWorld();
        var editor = world.Open();
        var document = editor.Document!;

        editor.SelectedTexture = editor.Textures.Single(texture => texture.Asset.Key == 4);
        Assert.AreEqual(TextureMaterialKind.Procedural, editor.TextureMaterialKind);
        editor.TextureRelief = 1.6;
        Assert.AreEqual(new WorldWallMaterial(0.55, 1.6, 4), document.WallMaterials[4]);
        Assert.ThrowsExactly<ArgumentException>(() => editor.TextureRoughness = 0.01);

        // Without a matching file name the maps must be chosen, and nothing changes until both are.
        editor.TextureMaterialKind = TextureMaterialKind.Scanned;
        editor.TextureNormalMap = "02";
        editor.TextureArmMap = "02";
        Assert.StartsWith("Not applied yet", editor.TextureMaterialHint);
        Assert.IsFalse(document.SurfaceMaterials.ContainsKey(4));
        editor.TextureArmMap = "03";
        editor.TextureRepeat = 3;
        editor.TextureNormalMap = null;
        Assert.AreEqual(new WorldSurfaceMaterial("02", "03", 3), document.SurfaceMaterials[4]);
        Assert.IsFalse(document.WallMaterials.ContainsKey(4));

        // A scan finds its own maps through the shared file name.
        editor.SelectedTexture = editor.Textures.Single(texture => texture.Asset.Key == 1);
        Assert.AreEqual(2, editor.TextureRepeat);
        editor.TextureMaterialKind = TextureMaterialKind.None;
        Assert.IsFalse(document.SurfaceMaterials.ContainsKey(1));
        editor.TextureMaterialKind = TextureMaterialKind.Scanned;
        Assert.AreEqual(new WorldSurfaceMaterial("02", "03"), document.SurfaceMaterials[1]);

        var saved = Path.Combine(world.Directory, "saved.world.json");
        editor.SaveWorldJsonTo(saved);
        Assert.IsTrue(WorldJsonDocumentService.Load(saved).Success);

        for (var step = 0; step < 5; ++step) {
            editor.UndoCommand.Execute(null);
        }
        Assert.AreEqual(new WorldSurfaceMaterial("02", "03", 2), document.SurfaceMaterials[1]);
        Assert.AreEqual(new WorldWallMaterial(0.55, 1.1, 4), document.WallMaterials[4]);
        Assert.IsFalse(document.SurfaceMaterials.ContainsKey(4));
        Assert.AreEqual(4, editor.SelectedTexture!.Asset.Key);
        Assert.AreEqual(1.1, editor.TextureRelief);
    }

    private static void AssertPreserved(string before, string after, bool compareValues)
    {
        using var source = JsonDocument.Parse(before);
        using var result = JsonDocument.Parse(after);
        var problems = new List<string>();
        Compare(source.RootElement, result.RootElement, string.Empty, compareValues, problems);
        Assert.HasCount(0, problems, string.Join(Environment.NewLine, problems.Take(20)));
    }

    private static void Compare(JsonElement before, JsonElement after, string path, bool compareValues, List<string> problems)
    {
        if (before.ValueKind != after.ValueKind) {
            problems.Add($"{path}: {before.ValueKind} became {after.ValueKind}");
        }
        else if (before.ValueKind == JsonValueKind.Object) {
            foreach (var property in before.EnumerateObject()) {
                var name = $"{path}.{property.Name}";
                if (after.TryGetProperty(property.Name, out var value)) {
                    Compare(property.Value, value, name, compareValues, problems);
                }
                else if (property.Value.ValueKind != JsonValueKind.Null
                    && !(property.Name == "collision" && property.Value.ValueKind == JsonValueKind.False)) {
                    // Models, columns and diagonal walls default to no collision, so that value may be left out.
                    problems.Add($"{name}: lost");
                }
            }
        }
        else if (before.ValueKind == JsonValueKind.Array) {
            if (before.GetArrayLength() != after.GetArrayLength()) {
                problems.Add($"{path}: {before.GetArrayLength()} items became {after.GetArrayLength()}");
                return;
            }
            foreach (var (left, right, index) in before.EnumerateArray().Zip(after.EnumerateArray(), Enumerable.Range(0, int.MaxValue))) {
                Compare(left, right, $"{path}[{index}]", compareValues, problems);
            }
        }
        else if (compareValues && (before.ValueKind == JsonValueKind.Number
            ? Math.Abs(before.GetDouble() - after.GetDouble()) > 1e-5
            : before.ToString() != after.ToString())) {
            problems.Add($"{path}: {before} became {after}");
        }
    }

    private sealed class TemporaryWorld : IDisposable
    {
        private readonly DirectoryInfo m_directory = System.IO.Directory.CreateTempSubdirectory("nurcade-material-");
        public string Directory => m_directory.FullName;

        public MainWindowViewModel Open()
        {
            foreach (var name in new[] { "brick_diff_1k.jpg", "brick_nor_gl_1k.jpg", "brick_arm_1k.jpg", "panel.png" }) {
                BitmapEncoder encoder = name.EndsWith(".jpg", StringComparison.Ordinal) ? new JpegBitmapEncoder() : new PngBitmapEncoder();
                encoder.Frames.Add(BitmapFrame.Create(BitmapSource.Create(1, 1, 96, 96,
                    PixelFormats.Bgr32, null, new byte[] { 64, 128, 192, 255 }, 4)));
                using var file = File.Create(Path.Combine(Directory, name));
                encoder.Save(file);
            }
            var path = Path.Combine(Directory, "input.world.json");
            File.WriteAllText(path, World);
            var editor = new MainWindowViewModel(loadDefaultWorld: false);
            editor.LoadWorldJsonFrom(path);
            return editor;
        }

        public void Dispose() => m_directory.Delete(recursive: true);
    }
}
