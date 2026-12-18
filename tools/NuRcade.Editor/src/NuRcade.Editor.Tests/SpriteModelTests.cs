using System.Text.Json;
using System.Windows.Media.Media3D;
using NuRcade.Editor.Core;

namespace NuRcade.Editor.Tests;

[TestClass]
public sealed class SpriteModelTests
{
    private const string Soldier = """
        { "asset": "Box", "scale": 0.5, "yawDegrees": -90, "hover": { "elevation": 0.2, "amplitude": 0, "seconds": 1 },
          "sounds": { "voice": [ { "file": "hello.wav" } ] }, "walkSounds": [ { "frame": 0, "file": "step.wav" } ],
          "rig": { "skin": [[0,0,0,0,1,0,0,0],[0,0,0,0,1,0,0,0],[1,0,0,0,1,0,0,0]],
                   "clips": { "idle": { "seconds": 1, "frames": [[[1,0,0,0,1,0,0,0,1,0,0,0],[1,0,0,0,1,0,0,0,1,0,1,0]]] } } } }
        """;

    [TestMethod]
    public void ThePreviewPlacesTheModelLikeTheGameAndKeepsTheSpriteSelectable()
    {
        var document = Document();
        var sprite = Add(document, "soldier");
        sprite.FacingDegrees = 90;
        sprite.ScaleCells = 2;
        var plain = Add(document, "ghost");

        var scene = WorldPreview3DBuilder.Build(document, selectedSprite: sprite);
        var faces = scene.HitTargets.Where(hit => ReferenceEquals(hit.Value.Sprite, sprite)).Select(hit => (GeometryModel3D)hit.Key).ToList();
        Assert.HasCount(2, faces); // The model and its selection outline; no billboard.
        var bounds = faces.Single(face => ((MeshGeometry3D)face.Geometry).Positions.Count == 3).Bounds;
        // Size 2 x 0.5 = 1 cell, raised by the hover; the idle pose lifts the third vertex from 1 to 2.
        // A yaw of 90 - 90 degrees leaves the model axes unrotated.
        Assert.AreEqual(0.5, bounds.X, 1e-6);
        Assert.AreEqual(1.0, bounds.SizeX, 1e-6);
        Assert.AreEqual(0.2, bounds.Y, 1e-6);
        Assert.AreEqual(2.0, bounds.SizeY, 1e-6);
        Assert.IsGreaterThan(1, scene.HitTargets.Count(hit => ReferenceEquals(hit.Value.Sprite, plain)));
        Assert.Contains("1 sprite billboard(s), 1 sprite model(s)", scene.Summary);

        document.ModelAssets.Clear();
        scene = WorldPreview3DBuilder.Build(document);
        Assert.Contains("2 sprite billboard(s), 0 sprite model(s)", scene.Summary);
    }

    [TestMethod]
    public void ChangingTheModelKeepsWhatDoesNotDependOnItsMesh()
    {
        var entry = JsonSerializer.Deserialize<JsonElement>(Soldier);
        Assert.IsTrue(SpriteModelDefinition.IsAnimated(entry));

        var scaled = (SpriteModelDefinition.Read(entry) with { Scale = 0.8 }).Apply(entry);
        Assert.AreEqual(0.8, scaled.GetProperty("scale").GetDouble());
        Assert.IsTrue(scaled.TryGetProperty("rig", out _));

        var replaced = (SpriteModelDefinition.Read(entry) with { Asset = "Other" }).Apply(entry);
        Assert.AreEqual("Other", replaced.GetProperty("asset").GetString());
        Assert.IsFalse(SpriteModelDefinition.IsAnimated(replaced));
        Assert.IsTrue(replaced.TryGetProperty("sounds", out _));
        Assert.IsTrue(replaced.TryGetProperty("hover", out _));
    }

    [TestMethod]
    public void TheSpritePanelAssignsAnImportedModelAndCanBeUndone()
    {
        var path = Path.GetFullPath(Path.Combine(AppContext.BaseDirectory,
            "../../../../../../../res/worlds/demo_embedded/demo.world.json"));
        var editor = new MainWindowViewModel(loadDefaultWorld: false);
        editor.LoadWorldJsonFrom(path);
        var document = editor.Document!;
        document.ModelAssets["Box"] = Box();
        Assert.IsTrue(editor.CanEditSpriteModel);
        Assert.IsFalse(editor.HasSpriteModel);
        var spriteSet = editor.SelectedSprite!.SpriteSet;

        editor.SpriteModelAsset = "Box";
        editor.SpriteModelScale = 0.7;
        editor.SpriteModelYawDegrees = 15;
        editor.SpriteModelAsset = null;
        Assert.AreEqual(new SpriteModelDefinition("Box", 0.7, 15), SpriteModelDefinition.Read(document.SpriteModels[spriteSet]));
        Assert.Contains("sprite model(s)", editor.Preview3DSummary);
        Assert.ThrowsExactly<ArgumentException>(() => editor.SpriteModelScale = 0);
        Assert.ThrowsExactly<ArgumentException>(() => editor.SpriteModelAsset = "Missing");

        document.SpriteModels["barrel"] = JsonSerializer.SerializeToElement(new { asset = "Box", debris = spriteSet });
        Assert.ThrowsExactly<ArgumentException>(() => editor.SpriteModelAsset = string.Empty);
        document.SpriteModels.Remove("barrel");
        editor.SpriteModelAsset = string.Empty;
        Assert.IsFalse(document.SpriteModels.ContainsKey(spriteSet));

        editor.UndoCommand.Execute(null);
        Assert.AreEqual(0.7, editor.SpriteModelScale);
        editor.UndoCommand.Execute(null);
        Assert.AreEqual(SpriteModelDefinition.ImportedYawDegrees, editor.SpriteModelYawDegrees);
        editor.UndoCommand.Execute(null);
        editor.UndoCommand.Execute(null);
        Assert.IsFalse(editor.HasSpriteModel);
    }

    private static WorldModelAsset Box() => new() {
        Texture = "01",
        Vertices = [[0, 0, 0, 0, 1, 0, 0, 0], [1, 0, 0, 0, 1, 0, 1, 0], [0, 1, 1, 0, 1, 0, 0, 1]],
        Indices = [0, 1, 2]
    };

    private static EditorMapDocument Document()
    {
        var document = new EditorMapDocument { WorldVersion = 3 };
        document.Rows.Add([new EditorMapCell(0, 0, 0)]);
        document.ModelAssets["Box"] = Box();
        document.SpriteModels["soldier"] = JsonSerializer.Deserialize<JsonElement>(Soldier);
        return document;
    }

    private static EditorSpriteInstance Add(EditorMapDocument document, string spriteSet)
    {
        var sprite = new EditorSpriteInstance { Name = spriteSet, SpriteSet = spriteSet, XCell = 0.5, YCell = 0.5, ScaleCells = 1 };
        document.AddSpriteInstance(sprite, 0, 0);
        return sprite;
    }
}
