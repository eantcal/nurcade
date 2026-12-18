using System.Windows.Media;
using System.Windows.Media.Media3D;

namespace NuRcade.Editor;

internal static class Preview3DFrame
{
    /// <summary>Fits a unit frame around a model, with a minimum size for flat ones.</summary>
    public static Matrix3D Around(Rect3D bounds)
    {
        var matrix = Matrix3D.Identity;
        matrix.Scale(new Vector3D(Math.Max(0.06, bounds.SizeX), Math.Max(0.06, bounds.SizeY), Math.Max(0.06, bounds.SizeZ)));
        matrix.Translate(new Vector3D(bounds.X, bounds.Y, bounds.Z));
        return matrix;
    }

    public static GeometryModel3D Create(Color color, double width, double height, double depth, double thickness)
    {
        var mesh = new MeshGeometry3D();
        int[] boxTriangles = [
            0, 3, 2, 0, 2, 1, 4, 5, 6, 4, 6, 7,
            0, 1, 5, 0, 5, 4, 2, 3, 7, 2, 7, 6,
            0, 4, 7, 0, 7, 3, 1, 2, 6, 1, 6, 5
        ];
        var half = thickness / 2;

        void AddBar(double x, double y, double z, double dx, double dy, double dz)
        {
            var start = mesh.Positions.Count;
            mesh.Positions.Add(new Point3D(x, y, z));
            mesh.Positions.Add(new Point3D(x + dx, y, z));
            mesh.Positions.Add(new Point3D(x + dx, y, z + dz));
            mesh.Positions.Add(new Point3D(x, y, z + dz));
            mesh.Positions.Add(new Point3D(x, y + dy, z));
            mesh.Positions.Add(new Point3D(x + dx, y + dy, z));
            mesh.Positions.Add(new Point3D(x + dx, y + dy, z + dz));
            mesh.Positions.Add(new Point3D(x, y + dy, z + dz));
            foreach (var vertex in boxTriangles) {
                mesh.TriangleIndices.Add(start + vertex);
            }
        }

        foreach (var y in new[] { -half, height - half }) {
            AddBar(-half, y, -half, width + thickness, thickness, thickness);
            AddBar(-half, y, depth - half, width + thickness, thickness, thickness);
            AddBar(-half, y, -half, thickness, thickness, depth + thickness);
            AddBar(width - half, y, -half, thickness, thickness, depth + thickness);
        }
        foreach (var x in new[] { -half, width - half }) {
            AddBar(x, -half, -half, thickness, height + thickness, thickness);
            AddBar(x, -half, depth - half, thickness, height + thickness, thickness);
        }

        mesh.Freeze();
        var material = new EmissiveMaterial(new SolidColorBrush(color));
        material.Freeze();
        return new GeometryModel3D(mesh, material) { BackMaterial = material };
    }
}
