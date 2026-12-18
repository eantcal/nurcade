using System.Runtime.CompilerServices;
using System.Text.Json;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Media3D;
using NuRcade.Editor.Core;

namespace NuRcade.Editor;

/// <summary>Builds the meshes of imported models once; the preview is rebuilt on every selection.</summary>
internal static class SpriteModelGeometry
{
    private sealed record PosedMesh(JsonElement Entry, MeshGeometry3D Mesh);
    private static readonly ConditionalWeakTable<WorldModelAsset, MeshGeometry3D> RestMeshes = [];
    private static readonly ConditionalWeakTable<WorldModelAsset, PosedMesh> PosedMeshes = [];

    public static MeshGeometry3D Rest(WorldModelAsset asset) => RestMeshes.GetValue(asset, source => Build(source, null));

    /// <summary>The first pose of the idle clip. Without a rig this is the mesh itself.</summary>
    public static MeshGeometry3D Posed(WorldModelAsset asset, JsonElement entry)
    {
        if (!entry.TryGetProperty("rig", out var rig)) {
            return Rest(asset);
        }
        if (PosedMeshes.TryGetValue(asset, out var cached) && cached.Entry.Equals(entry)) {
            return cached.Mesh;
        }
        var mesh = IdlePose(rig, asset.Vertices.Length) is { } pose ? Build(asset, pose) : Rest(asset);
        PosedMeshes.AddOrUpdate(asset, new PosedMesh(entry, mesh));
        return mesh;
    }

    private static MeshGeometry3D Build(WorldModelAsset asset, Matrix3D[]? pose)
    {
        var positions = new Point3DCollection(asset.Vertices.Length);
        var normals = new Vector3DCollection(asset.Vertices.Length);
        var coordinates = new PointCollection(asset.Vertices.Length);
        for (var i = 0; i < asset.Vertices.Length; ++i) {
            var vertex = asset.Vertices[i];
            var position = new Point3D(vertex[0], vertex[1], vertex[2]);
            var normal = new Vector3D(vertex[3], vertex[4], vertex[5]);
            if (pose is not null) {
                position = pose[i].Transform(position);
                normal = pose[i].Transform(normal);
            }
            if (normal.LengthSquared > 0) {
                normal.Normalize();
            }
            positions.Add(position);
            normals.Add(normal);
            coordinates.Add(new Point(vertex[6], vertex[7]));
        }
        var mesh = new MeshGeometry3D {
            Positions = positions,
            Normals = normals,
            TextureCoordinates = coordinates,
            TriangleIndices = new Int32Collection(asset.Indices.Select(index => (int)index))
        };
        mesh.Freeze();
        return mesh;
    }

    // One blended bone matrix per vertex, or null when the rig does not fit the mesh.
    private static Matrix3D[]? IdlePose(JsonElement rig, int vertexCount)
    {
        try {
            var bones = rig.GetProperty("clips").GetProperty("idle").GetProperty("frames")[0].EnumerateArray()
                .Select(bone => bone.EnumerateArray().Select(value => value.GetDouble()).ToArray()).ToArray();
            var skin = rig.GetProperty("skin");
            if (skin.GetArrayLength() != vertexCount || bones.Any(bone => bone.Length != 12)) {
                return null;
            }
            var pose = new Matrix3D[vertexCount];
            var index = 0;
            Span<double> blend = stackalloc double[12];
            Span<double> influence = stackalloc double[8];
            foreach (var entry in skin.EnumerateArray()) {
                var field = 0;
                foreach (var value in entry.EnumerateArray()) {
                    influence[field++] = value.GetDouble();
                }
                var total = influence[4] + influence[5] + influence[6] + influence[7];
                blend.Clear();
                for (var i = 0; i < 4; ++i) {
                    var bone = bones[(int)influence[i]];
                    for (var k = 0; k < 12; ++k) {
                        blend[k] += bone[k] * influence[i + 4] / total;
                    }
                }
                pose[index++] = new Matrix3D(
                    blend[0], blend[1], blend[2], 0,
                    blend[3], blend[4], blend[5], 0,
                    blend[6], blend[7], blend[8], 0,
                    blend[9], blend[10], blend[11], 1);
            }
            return pose;
        }
        catch (Exception error) when (error is InvalidOperationException or KeyNotFoundException or IndexOutOfRangeException or FormatException) {
            return null;
        }
    }
}
