using System.Windows;
using System.Windows.Media.Media3D;
using NuRcade.Editor.Core;

namespace NuRcade.Editor.Tests;

[TestClass]
public sealed class ModelViewportEditingTests
{
    [TestMethod]
    public void MouseTransformsAffectOnlyThePickedInstanceAndUndoAsOneGesture()
    {
        WithModelWorld(viewModel => {
            var first = viewModel.Models[0].Instance;
            var selected = viewModel.Models[1].Instance;
            var selectedHit = viewModel.Preview3DHitTargets.Single(entry => ReferenceEquals(entry.Value.Model, selected));
            viewModel.SelectPreview3DTarget(selectedHit.Key);
            Assert.AreSame(viewModel.Models[1], viewModel.SelectedModel);
            Assert.IsNotNull(viewModel.DisplayedModelOutline);

            var initial = ModelPose.Read(selected);
            var scene = viewModel.Preview3DModel;
            var bounds = selectedHit.Key.Bounds;
            var move = Drag(selected, ModelMouseTool.Move, new Point(435, 260));
            viewModel.PreviewModelTransform(move);
            Assert.AreSame(scene, viewModel.Preview3DModel);
            Assert.AreEqual(initial, ModelPose.Read(selected));
            Assert.AreNotEqual(bounds, selectedHit.Key.Bounds);
            viewModel.FinishModelTransform(move, commit: true);
            Assert.AreEqual(move.Current, ModelPose.Read(selected));
            Assert.AreEqual(initial, ModelPose.Read(first));
            Assert.AreSame(scene, viewModel.Preview3DModel);

            var rotate = Drag(selected, ModelMouseTool.Rotate, new Point(450, 300));
            viewModel.FinishModelTransform(rotate, commit: true);
            Assert.AreEqual(30.0, selected.YawDegrees);
            var scale = Drag(selected, ModelMouseTool.Scale, new Point(400, 250));
            viewModel.PreviewModelTransform(scale);
            Assert.AreEqual(1.0, selected.ScaleCells);
            viewModel.FinishModelTransform(scale, commit: false);
            Assert.AreEqual(1.0, selected.ScaleCells);
            viewModel.FinishModelTransform(scale, commit: true);
            Assert.IsGreaterThan(1.0, selected.ScaleCells);

            viewModel.UndoCommand.Execute(null);
            Assert.AreEqual(1.0, selected.ScaleCells);
            viewModel.UndoCommand.Execute(null);
            Assert.AreEqual(0.0, selected.YawDegrees);
            viewModel.UndoCommand.Execute(null);
            Assert.AreEqual(initial, ModelPose.Read(selected));
            viewModel.RedoCommand.Execute(null);
            Assert.AreEqual(move.Current, ModelPose.Read(selected));
        });
    }

    [TestMethod]
    public void OrbitWithFrameModeKeepsTheSceneCachedUntilRelease()
    {
        WithModelWorld(viewModel => {
            var scene = viewModel.Preview3DModel;
            var cameraPosition = viewModel.Preview3DCamera.Position;
            viewModel.PreviewFrameWhileOrbiting = true;
            viewModel.BeginPreviewOrbit();
            var frame = viewModel.DisplayedPreview3DModel;
            Assert.IsInstanceOfType<GeometryModel3D>(frame);

            viewModel.DragPreview3D(50, 20);
            viewModel.DragPreview3D(50, 20);
            Assert.AreNotEqual(cameraPosition, viewModel.Preview3DCamera.Position);
            Assert.AreSame(scene, viewModel.Preview3DModel);
            Assert.AreSame(frame, viewModel.DisplayedPreview3DModel);

            viewModel.EndPreviewOrbit();
            Assert.IsFalse(viewModel.IsPreviewFrameVisible);
            Assert.AreSame(viewModel.Preview3DModel, viewModel.DisplayedPreview3DModel);
            Assert.AreNotSame(scene, viewModel.Preview3DModel);
            Assert.HasCount(2, viewModel.Preview3DHitTargets.Values.Where(target => target.Kind == WorldPreview3DHitKind.Model));
        });
    }

    private static PreviewModelDrag Drag(WorldModelInstance model, ModelMouseTool tool, Point end)
    {
        var camera = new PerspectiveCamera(new Point3D(1.5, 5, 1.5), new Vector3D(0, -1, 0), new Vector3D(0, 0, -1), 50);
        var drag = new PreviewModelDrag(model, tool, new Size(800, 600), camera, new Point(400, 300),
            new Point3D(1.5, 0.5, 1.5));
        drag.Update(end, 4, 4, 512);
        return drag;
    }

    private static void WithModelWorld(Action<MainWindowViewModel> test)
    {
        var directory = Directory.CreateTempSubdirectory("nurcade-model-viewport-");
        try {
            var path = Path.Combine(directory.FullName, "models.world.json");
            var world = new WorldDocument {
                Version = 3,
                Grid = new() { Columns = 4, Rows = 4 },
                Cells = Enumerable.Range(0, 4).Select(_ => new List<string> { "00", "00", "00", "00" }).ToList(),
                Blocks = new() { ["00"] = new() },
                Textures = new() { ["01"] = new() { File = "missing.png" } },
                ModelAssets = new() { ["Triangle"] = new() {
                    Texture = "01", Vertices = [[0, 0, 0, 0, 1, 0, 0, 0], [1, 0, 0, 0, 1, 0, 1, 0], [0, 1, 1, 0, 1, 0, 0, 1]],
                    Indices = [0, 1, 2]
                } },
                Models = [new() { Asset = "Triangle", XCell = 1.5, YCell = 1.5 }, new() { Asset = "Triangle", XCell = 1.5, YCell = 1.5 }]
            };
            WorldJsonDocumentService.Save(world, path);
            var viewModel = new MainWindowViewModel(loadDefaultWorld: false);
            viewModel.LoadWorldJsonFrom(path);
            test(viewModel);
        }
        finally {
            directory.Delete(recursive: true);
        }
    }
}
