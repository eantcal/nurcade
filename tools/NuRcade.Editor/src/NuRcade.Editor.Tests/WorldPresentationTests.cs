using NuRcade.Editor.Core;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace NuRcade.Editor.Tests;

[TestClass]
public sealed class WorldPresentationTests
{
    [TestMethod]
    public void EditorAndPlayableExportPreserveTheOpeningAndLevelSettings()
    {
        var source = Directory.CreateTempSubdirectory("nurcade-presentation-");
        var package = Directory.CreateTempSubdirectory("nurcade-preview-");
        try {
            var input = Path.Combine(source.FullName, "input.world.json");
            var output = Path.Combine(source.FullName, "saved.world.json");
            var mesh = new WorldModelAsset {
                Texture = "01",
                Vertices = [[0, 0, 0, 0, 1, 0, 0, 0], [1, 0, 0, 0, 1, 0, 1, 0], [0, 1, 1, 0, 1, 0, 0, 1]],
                Indices = [0, 1, 2]
            };
            var encoder = new PngBitmapEncoder();
            encoder.Frames.Add(BitmapFrame.Create(BitmapSource.Create(1, 1, 96, 96,
                PixelFormats.Bgra32, null, new byte[] { 64, 128, 192, 255 }, 4)));
            using (var image = new MemoryStream()) {
                encoder.Save(image);
                foreach (var name in new[] { "mesh.png", "pbr.png", "daylight.png", "inside.png", "coast.png" }) {
                    File.WriteAllBytes(Path.Combine(source.FullName, name), image.ToArray());
                }
            }
            var world = new WorldDocument {
                Version = 3,
                Grid = new() { Columns = 1, Rows = 1, DefaultWallHeight = 640 },
                Cells = [["00"]],
                Blocks = new() { ["00"] = new() { LegacyPackedCell = "0" } },
                Textures = new() {
                    ["01"] = new() { File = "mesh.png" },
                    ["02"] = new() { File = "pbr.png" },
                    ["03"] = new() { File = "daylight.png" }
                },
                DefaultHorizonImage = "coast.png",
                PlayerStart = new() { XCell = 0.5, YCell = 0.5 },
                PlayerTurn = new() { BaseDegreesPerSecond = 95 },
                MessageLog = new() { MaxLines = 2, AmmoPickup = "Resupplied" },
                ActiveLayer = "lobby",
                StartLayer = "roof",
                ModelAssets = new() { ["Ship"] = mesh, ["Hatch"] = mesh, ["Spare"] = mesh },
                Layers = [
                    new() {
                        Id = "lobby", Name = "Lobby", Cells = [["00"]], DefaultHorizonImage = "inside.png",
                        PlayerTurn = new() { BaseDegreesPerSecond = 60 },
                        MessageLog = new() { Enabled = false },
                        SpriteInstances = [new() { Name = "Crate", SpriteSet = "crate", XCell = 0.5, YCell = 0.5 }]
                    },
                    new() { Id = "roof", Name = "Roof", Cells = [["00"]], Models = [
                        new() { Asset = "Ship", XCell = 0.5, YCell = 0.5 },
                        new() { Asset = "Hatch", XCell = 0.6, YCell = 0.5 }
                    ] }
                ]
            };
            world.SpriteModels = new() {
                ["vase"] = System.Text.Json.JsonSerializer.SerializeToElement(new { asset = "Ship", scale = 0.5 })
            };
            WorldJsonDocumentService.Save(world, input);
            var editor = new MainWindowViewModel(loadDefaultWorld: false);
            editor.LoadWorldJsonFrom(input);
            Assert.AreEqual("roof", editor.WorldStartLayerId);
            editor.SelectedWorldLayer = editor.WorldLayers[1];
            editor.WorldPanorama360 = true;
            editor.WorldSolarSkyMask = "03";
            editor.WorldOpeningModel = "Ship";
            editor.WorldOpeningRamp = "Hatch";
            editor.WorldOpeningRampJson = """
                {"asset":"Hatch","camera":{"xCell":0.2,"yCell":0.6,"facingDegrees":45},
                 "hinge":{"heightFraction":0.3,"forwardFraction":0.1,"closedDegrees":120}}
                """;
            var ship = editor.Models.Single(model => model.Asset == "Ship");
            ship.Metallic = 0.8;
            ship.Roughness = 0.3;
            ship.PanoramaReflection = 0.45;
            ship.MetallicRoughnessTexture = "02";
            ship.NormalTexture = "02";
            ship.WalkwayJson = """{"floors":[[-1,1,0.5,0.5,0,0.1]],"walls":[[-0.5,-1,-0.5,1]]}""";
            editor.SelectedWorldLayer = editor.WorldLayers[0];
            editor.SaveWorldJsonTo(output);
            editor.LoadWorldJsonFrom(output);

            var result = EditorSceneExporter.Export(editor.Document!, Path.Combine(package.FullName, "preview.nurcadeproj.json"));
            foreach (var path in new[] { output, result.WorldPath }) {
                var loaded = WorldJsonDocumentService.Load(path);
                Assert.IsTrue(loaded.Success, string.Join(Environment.NewLine, loaded.Errors));
                var saved = loaded.Document!;
                Assert.AreEqual("lobby", saved.ActiveLayer);
                Assert.AreEqual("roof", saved.StartLayer);
                Assert.AreEqual("Ship", saved.LandingIntroModel);
                Assert.AreEqual(0.3, saved.LandingIntroRamp!.Hinge!.HeightFraction);
                Assert.AreEqual(0.2, saved.LandingIntroRamp.Camera!.XCell);
                Assert.AreEqual("03", saved.Layers[1].SolarSkyMask);
                Assert.IsTrue(saved.Layers[1].Panorama360);
                Assert.AreEqual(640, saved.Layers[1].Grid!.DefaultWallHeight);
                Assert.AreEqual(0.8, saved.ModelAssets!["Ship"].Material!.Metallic);
                Assert.AreEqual("02", saved.ModelAssets["Ship"].Material!.NormalTexture);
                Assert.IsNotNull(saved.ModelAssets["Ship"].Walkway);
                Assert.Contains("Spare", saved.ModelAssets.Keys);
                Assert.AreEqual(0.5, saved.SpriteModels!["vase"].GetProperty("scale").GetDouble());
                Assert.AreEqual("0", saved.Blocks["00"].LegacyPackedCell);
                Assert.AreEqual(95, saved.PlayerTurn.BaseDegreesPerSecond);
                Assert.AreEqual(60, saved.Layers[0].PlayerTurn!.BaseDegreesPerSecond);
                Assert.AreEqual("Resupplied", saved.MessageLog!.AmmoPickup);
                Assert.IsFalse(saved.Layers[0].MessageLog!.Enabled ?? true);
                Assert.HasCount(0, saved.SpriteInstances);
                Assert.HasCount(1, saved.Layers[0].SpriteInstances);
                Assert.EndsWith("coast.png", saved.DefaultHorizonImage!);
                Assert.EndsWith("inside.png", saved.Layers[0].DefaultHorizonImage!);
            }
        }
        finally {
            source.Delete(recursive: true);
            package.Delete(recursive: true);
        }
    }

    [TestMethod]
    public void SolarMaskUpgradesAWorldWithout3DObjects()
    {
        var map = new EditorMapDocument {
            DefaultHorizonImage = "sky.png", Panorama360 = true, SolarSkyMask = "01"
        };
        map.Rows.Add([new EditorMapCell(0, 0, 0)]);
        map.TextureMap[1] = "mask.png";

        var modern = LegacyWorldConverter.FromEditorMap(map);
        var legacy = LegacyWorldConverter.FromEditorMap(map, exportVersion2: true);
        Assert.AreEqual(3, modern.Version);
        Assert.AreEqual("01", modern.SolarSkyMask);
        Assert.AreEqual(2, legacy.Version);
        Assert.IsNull(legacy.SolarSkyMask);
    }
}
