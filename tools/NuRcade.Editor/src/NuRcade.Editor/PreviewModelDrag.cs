using System.Windows;
using System.Windows.Media.Media3D;
using NuRcade.Editor.Core;

namespace NuRcade.Editor;

public enum ModelMouseTool
{
    Move,
    Rotate,
    Scale
}

internal readonly record struct ModelPose(double X, double Y, double Yaw, double Scale)
{
    public static ModelPose Read(WorldModelInstance model) =>
        new(model.XCell, model.YCell, model.YawDegrees, model.ScaleCells);

    public void Apply(WorldModelInstance model)
    {
        model.XCell = X;
        model.YCell = Y;
        model.YawDegrees = Yaw;
        model.ScaleCells = Scale;
    }
}

internal sealed class PreviewModelDrag(
    WorldModelInstance model, ModelMouseTool tool, Size viewport, PerspectiveCamera camera,
    Point start, Point3D hit)
{
    public WorldModelInstance Model { get; } = model;
    public ModelPose Original { get; } = ModelPose.Read(model);
    public ModelPose Current { get; private set; } = ModelPose.Read(model);

    public void Update(Point pointer, int columns, int rows, int cellDepth)
    {
        var delta = pointer - start;
        Current = tool switch {
            ModelMouseTool.Rotate => Original with { Yaw = ((Original.Yaw + delta.X * 0.6) % 360 + 360) % 360 },
            ModelMouseTool.Scale => Original with {
                Scale = Math.Clamp(Original.Scale * Math.Exp(Math.Clamp(-delta.Y * 0.012, -8, 8)),
                    Math.Min(0.02, Original.Scale), Math.Max(Original.Scale, float.MaxValue / (double)cellDepth - Model.ElevationCells))
            },
            _ => Move(pointer, columns, rows)
        };
    }

    private ModelPose Move(Point pointer, int columns, int rows)
    {
        var forward = camera.LookDirection;
        forward.Normalize();
        var right = Vector3D.CrossProduct(forward, camera.UpDirection);
        right.Normalize();
        var up = Vector3D.CrossProduct(right, forward);
        var tangent = Math.Tan(camera.FieldOfView * Math.PI / 360);

        Point3D? OnPlane(Point pixel)
        {
            var ray = forward + right * ((2 * pixel.X - viewport.Width) * tangent / viewport.Width)
                + up * ((viewport.Height - 2 * pixel.Y) * tangent / viewport.Width);
            if (Math.Abs(ray.Y) < 0.00001) {
                return null;
            }
            var distance = (hit.Y - camera.Position.Y) / ray.Y;
            return distance >= 0 ? camera.Position + ray * distance : null;
        }

        var first = OnPlane(start);
        var last = OnPlane(pointer);
        Vector3D translation;
        if (first is { } origin && last is { } destination) {
            translation = destination - origin;
        }
        else {
            // Near eye level, a horizontal-plane intersection can be behind the camera.
            var depth = Math.Max(0.1, Vector3D.DotProduct(hit - camera.Position, forward));
            var delta = pointer - start;
            translation = (right * delta.X - up * delta.Y) * (2 * depth * tangent / viewport.Width);
        }
        return Original with {
            X = Math.Clamp(Original.X + translation.X, 0, Math.BitDecrement((double)columns)),
            Y = Math.Clamp(Original.Y + translation.Z, 0, Math.BitDecrement((double)rows))
        };
    }
}
