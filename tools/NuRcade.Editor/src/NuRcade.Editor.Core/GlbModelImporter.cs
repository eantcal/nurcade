using System.Buffers.Binary;
using System.Numerics;
using System.Text.Json;

namespace NuRcade.Editor.Core;

public sealed record GlbModelImport(WorldModelAsset Geometry, byte[] BaseColorImage);

public static class GlbModelImporter
{
    public static GlbModelImport Import(string path)
    {
        var data = File.ReadAllBytes(path);
        if (data.Length < 20 || ReadUInt(data) != 0x46546C67 || ReadUInt(data.AsSpan(4)) != 2
            || ReadUInt(data.AsSpan(8)) != data.Length) {
            throw new InvalidDataException("Expected a complete glTF 2.0 binary (.glb) file.");
        }

        var offset = 12;
        using var json = JsonDocument.Parse(ReadChunk(data, ref offset, 0x4E4F534A));
        var binary = ReadChunk(data, ref offset, 0x004E4942);
        return ReadModel(json.RootElement, binary);
    }

    private static GlbModelImport ReadModel(JsonElement root, ReadOnlyMemory<byte> binary)
    {
        if (root.GetProperty("asset").GetProperty("version").GetString() != "2.0"
            || HasEntries(root, "extensionsRequired") || HasEntries(root, "animations") || HasEntries(root, "skins")
            || root.GetProperty("buffers").GetArrayLength() != 1
            || root.GetProperty("buffers")[0].TryGetProperty("uri", out _)) {
            throw new InvalidDataException("Import requires a static core glTF 2.0 model with embedded resources.");
        }

        var (mesh, transform) = FindMesh(root);
        var primitives = mesh.GetProperty("primitives");
        if (primitives.GetArrayLength() != 1 || !Matrix4x4.Invert(transform, out var inverse)) {
            throw new InvalidDataException("Import requires one textured mesh primitive and an invertible node transform.");
        }
        var primitive = primitives[0];
        if (IntOr(primitive, "mode", 4) != 4 || primitive.TryGetProperty("targets", out _)) {
            throw new InvalidDataException("Only static triangle geometry is supported.");
        }

        var attributes = primitive.GetProperty("attributes");
        var locations = ReadVectors(root, binary, attributes.GetProperty("POSITION").GetInt32(), 3);
        var uv = ReadVectors(root, binary, attributes.GetProperty("TEXCOORD_0").GetInt32(), 2);
        var sourceNormals = attributes.TryGetProperty("NORMAL", out var normalAccessor)
            ? ReadVectors(root, binary, normalAccessor.GetInt32(), 3)
            : null;
        if (locations.Length < 3 || uv.Length != locations.Length
            || (sourceNormals is not null && sourceNormals.Length != locations.Length)) {
            throw new InvalidDataException("Vertex positions, texture coordinates and normals must have matching counts.");
        }

        var indices = primitive.TryGetProperty("indices", out var indexAccessor)
            ? ReadIndices(root, binary, indexAccessor.GetInt32())
            : Enumerable.Range(0, locations.Length).Select(index => (uint)index).ToArray();
        if (indices.Length == 0 || indices.Length % 3 != 0 || indices.Any(index => index >= locations.Length)) {
            throw new InvalidDataException("The mesh has an invalid triangle index.");
        }
        if (transform.GetDeterminant() < 0) {
            for (var i = 0; i < indices.Length; i += 3) {
                (indices[i + 1], indices[i + 2]) = (indices[i + 2], indices[i + 1]);
            }
        }

        var positions = locations.Select(value => Vector3.Transform(value, transform)).ToArray();
        if (positions.Any(point => !IsFinite(point))) {
            throw new InvalidDataException("The model contains a non-finite vertex position.");
        }
        var minimum = positions.Aggregate(Vector3.Min);
        var maximum = positions.Aggregate(Vector3.Max);
        var height = maximum.Y - minimum.Y;
        if (!float.IsFinite(height) || height <= 0) {
            throw new InvalidDataException("The model must have a positive vertical extent.");
        }
        var anchor = new Vector3(minimum.X * 0.5f + maximum.X * 0.5f, minimum.Y,
            minimum.Z * 0.5f + maximum.Z * 0.5f);
        var normalMatrix = Matrix4x4.Transpose(inverse);
        var normals = sourceNormals is null
            ? GenerateNormals(positions, indices)
            : sourceNormals.Select(value => Vector3.TransformNormal(value, normalMatrix)).ToArray();
        var vertices = new float[positions.Length][];
        for (var i = 0; i < positions.Length; ++i) {
            var position = (positions[i] - anchor) / height;
            if (!IsFinite(position)) {
                throw new InvalidDataException("The normalized mesh exceeds the supported coordinate range.");
            }
            var normal = normals[i].LengthSquared() > 0 ? Vector3.Normalize(normals[i]) : Vector3.UnitY;
            if (!IsFinite(normal)) {
                throw new InvalidDataException("The model contains an invalid vertex normal.");
            }
            vertices[i] = [position.X, position.Y, position.Z, normal.X, normal.Y, normal.Z, uv[i].X, uv[i].Y];
        }

        var image = ReadBaseColorImage(root, primitive, binary);
        return new GlbModelImport(new WorldModelAsset { Vertices = vertices, Indices = indices }, image);
    }

    private static (JsonElement Mesh, Matrix4x4 Transform) FindMesh(JsonElement root)
    {
        var scene = root.GetProperty("scenes")[IntOr(root, "scene", 0)];
        var nodes = root.GetProperty("nodes");
        var pending = new Stack<(int Index, Matrix4x4 Parent)>();
        foreach (var sceneNode in scene.GetProperty("nodes").EnumerateArray()) {
            pending.Push((sceneNode.GetInt32(), Matrix4x4.Identity));
        }

        var visited = new HashSet<int>();
        (JsonElement Mesh, Matrix4x4 Transform)? result = null;
        while (pending.TryPop(out var entry)) {
            if (!visited.Add(entry.Index)) {
                throw new InvalidDataException("A glTF scene must be a tree of nodes.");
            }
            var node = nodes[entry.Index];
            var transform = ReadTransform(node) * entry.Parent;
            if (node.TryGetProperty("mesh", out var mesh)) {
                if (result.HasValue) {
                    throw new InvalidDataException("Import currently supports one mesh in the active scene.");
                }
                result = (root.GetProperty("meshes")[mesh.GetInt32()], transform);
            }
            if (node.TryGetProperty("children", out var children)) {
                foreach (var child in children.EnumerateArray()) {
                    pending.Push((child.GetInt32(), transform));
                }
            }
        }
        return result ?? throw new InvalidDataException("The active glTF scene contains no mesh.");
    }

    private static Matrix4x4 ReadTransform(JsonElement node)
    {
        if (node.TryGetProperty("matrix", out var matrix)) {
            var m = matrix.EnumerateArray().Select(value => value.GetSingle()).ToArray();
            if (m.Length != 16 || m[3] != 0 || m[7] != 0 || m[11] != 0 || m[15] != 1) {
                throw new InvalidDataException("The mesh node requires an affine 4×4 matrix.");
            }
            // glTF stores column-major matrices. System.Numerics applies row vectors.
            return new Matrix4x4(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7],
                m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);
        }
        var s = ReadArray(node, "scale", [1, 1, 1]);
        var r = ReadArray(node, "rotation", [0, 0, 0, 1]);
        var t = ReadArray(node, "translation", [0, 0, 0]);
        var rotation = Quaternion.Normalize(new Quaternion(r[0], r[1], r[2], r[3]));
        return Matrix4x4.CreateScale(s[0], s[1], s[2])
            * Matrix4x4.CreateFromQuaternion(rotation)
            * Matrix4x4.CreateTranslation(t[0], t[1], t[2]);
    }

    private static float[] ReadArray(JsonElement node, string key, float[] defaults)
    {
        if (!node.TryGetProperty(key, out var values)) {
            return defaults;
        }
        if (values.GetArrayLength() != defaults.Length) {
            throw new InvalidDataException($"Invalid glTF node {key}.");
        }
        return values.EnumerateArray().Select(value => value.GetSingle()).ToArray();
    }

    private static Vector3[] ReadVectors(JsonElement root, ReadOnlyMemory<byte> binary, int index, int components)
    {
        var accessor = root.GetProperty("accessors")[index];
        if (accessor.GetProperty("componentType").GetInt32() != 5126
            || accessor.GetProperty("type").GetString() != (components == 3 ? "VEC3" : "VEC2")) {
            throw new InvalidDataException("Expected floating-point glTF vertex attributes.");
        }
        var (data, stride, count) = ReadAccessor(root, binary, accessor, components * sizeof(float));
        var values = new Vector3[count];
        for (var i = 0; i < count; ++i) {
            var bytes = data.Span[(i * stride)..];
            var x = BinaryPrimitives.ReadSingleLittleEndian(bytes);
            var y = BinaryPrimitives.ReadSingleLittleEndian(bytes[4..]);
            var z = components == 3 ? BinaryPrimitives.ReadSingleLittleEndian(bytes[8..]) : 0;
            values[i] = new Vector3(x, y, z);
            if (!IsFinite(values[i])) {
                throw new InvalidDataException("A glTF vertex attribute is not finite.");
            }
        }
        return values;
    }

    private static uint[] ReadIndices(JsonElement root, ReadOnlyMemory<byte> binary, int index)
    {
        var accessor = root.GetProperty("accessors")[index];
        if (accessor.GetProperty("type").GetString() != "SCALAR") {
            throw new InvalidDataException("Expected a scalar glTF index accessor.");
        }
        var size = accessor.GetProperty("componentType").GetInt32() switch {
            5121 => 1,
            5123 => 2,
            5125 => 4,
            _ => throw new InvalidDataException("Expected unsigned glTF triangle indices.")
        };
        var (data, stride, count) = ReadAccessor(root, binary, accessor, size);
        var indices = new uint[count];
        for (var i = 0; i < count; ++i) {
            var bytes = data.Span[(i * stride)..];
            indices[i] = size switch { 1 => bytes[0], 2 => BinaryPrimitives.ReadUInt16LittleEndian(bytes), _ => ReadUInt(bytes) };
        }
        return indices;
    }

    private static (ReadOnlyMemory<byte> Data, int Stride, int Count) ReadAccessor(
        JsonElement root, ReadOnlyMemory<byte> binary, JsonElement accessor, int elementSize)
    {
        if (accessor.TryGetProperty("sparse", out _)) {
            throw new InvalidDataException("Sparse glTF accessors are not supported.");
        }
        var view = root.GetProperty("bufferViews")[accessor.GetProperty("bufferView").GetInt32()];
        var bytes = ReadView(view, binary);
        var stride = IntOr(view, "byteStride", elementSize);
        var count = accessor.GetProperty("count").GetInt32();
        var offset = IntOr(accessor, "byteOffset", 0);
        if (stride < elementSize || count <= 0 || offset < 0
            || offset + (long)(count - 1) * stride + elementSize > bytes.Length) {
            throw new InvalidDataException("A glTF accessor extends beyond its buffer view.");
        }
        return (bytes[offset..], stride, count);
    }

    private static byte[] ReadBaseColorImage(JsonElement root, JsonElement primitive, ReadOnlyMemory<byte> binary)
    {
        var material = root.GetProperty("materials")[primitive.GetProperty("material").GetInt32()];
        var pbr = material.GetProperty("pbrMetallicRoughness");
        var baseColor = pbr.GetProperty("baseColorTexture");
        if ((material.TryGetProperty("alphaMode", out var alpha) && alpha.GetString() != "OPAQUE")
            || IntOr(baseColor, "texCoord", 0) != 0 || baseColor.TryGetProperty("extensions", out _)
            || (pbr.TryGetProperty("baseColorFactor", out var tint)
                && tint.EnumerateArray().Any(component => component.GetSingle() != 1))) {
            throw new InvalidDataException("Use an opaque, untinted base-color texture on TEXCOORD_0.");
        }
        var texture = root.GetProperty("textures")[baseColor.GetProperty("index").GetInt32()];
        var image = root.GetProperty("images")[texture.GetProperty("source").GetInt32()];
        if (image.GetProperty("mimeType").GetString() is not ("image/png" or "image/jpeg")) {
            throw new InvalidDataException("Use an embedded PNG or JPEG base-color image.");
        }
        return ReadView(root.GetProperty("bufferViews")[image.GetProperty("bufferView").GetInt32()], binary).ToArray();
    }

    private static Vector3[] GenerateNormals(Vector3[] positions, uint[] indices)
    {
        var normals = new Vector3[positions.Length];
        for (var i = 0; i < indices.Length; i += 3) {
            var a = indices[i];
            var b = indices[i + 1];
            var c = indices[i + 2];
            var normal = Vector3.Cross(positions[b] - positions[a], positions[c] - positions[a]);
            normals[a] += normal;
            normals[b] += normal;
            normals[c] += normal;
        }
        return normals;
    }

    private static ReadOnlyMemory<byte> ReadView(JsonElement view, ReadOnlyMemory<byte> binary)
    {
        var length = view.GetProperty("byteLength").GetInt32();
        var offset = IntOr(view, "byteOffset", 0);
        if (view.GetProperty("buffer").GetInt32() != 0 || length <= 0 || offset < 0 || (long)offset + length > binary.Length) {
            throw new InvalidDataException("Invalid glTF buffer view.");
        }
        return binary.Slice(offset, length);
    }

    private static ReadOnlyMemory<byte> ReadChunk(byte[] data, ref int offset, uint type)
    {
        var length = data.Length - offset >= 8 ? ReadUInt(data.AsSpan(offset)) : 0;
        if (length == 0 || length % 4 != 0 || length > data.Length - offset - 8
            || ReadUInt(data.AsSpan(offset + 4)) != type) {
            throw new InvalidDataException("The GLB JSON or binary chunk is missing or invalid.");
        }
        offset += 8 + (int)length;
        return data.AsMemory(offset - (int)length, (int)length);
    }

    private static uint ReadUInt(ReadOnlySpan<byte> data) => BinaryPrimitives.ReadUInt32LittleEndian(data);
    private static int IntOr(JsonElement node, string key, int fallback) =>
        node.TryGetProperty(key, out var value) ? value.GetInt32() : fallback;
    private static bool HasEntries(JsonElement node, string key) =>
        node.TryGetProperty(key, out var values) && values.GetArrayLength() > 0;
    private static bool IsFinite(Vector3 value) =>
        float.IsFinite(value.X) && float.IsFinite(value.Y) && float.IsFinite(value.Z);
}
