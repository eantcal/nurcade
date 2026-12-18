using System.Text.Json;
using System.Text.Json.Nodes;

namespace NuRcade.Editor.Core;

/// <summary>
/// The editable part of a <c>spriteModels</c> entry: which imported model replaces a sprite set, and how it stands.
/// Everything else in the entry (clips, sounds, fragments) is authored in JSON and kept as it is.
/// </summary>
public sealed record SpriteModelDefinition(string Asset, double Scale = 1, double YawDegrees = 0)
{
    // glTF models face +Z, while a sprite at 0 degrees faces +X.
    public const double ImportedYawDegrees = -90;
    private static readonly string[] MeshFields = ["rig", "animations", "walkSounds"];

    public static SpriteModelDefinition Read(JsonElement entry) => new(
        entry.ValueKind == JsonValueKind.Object && entry.TryGetProperty("asset", out var asset)
            && asset.ValueKind == JsonValueKind.String ? asset.GetString()! : string.Empty,
        Number(entry, "scale", 1),
        Number(entry, "yawDegrees", 0));

    public static double HoverElevation(JsonElement entry) =>
        entry.ValueKind == JsonValueKind.Object && entry.TryGetProperty("hover", out var hover) ? Number(hover, "elevation", 0) : 0;

    /// <summary>True when the entry has animation data tied to the vertices of its current model.</summary>
    public static bool IsAnimated(JsonElement entry) =>
        entry.ValueKind == JsonValueKind.Object && MeshFields.Any(field => entry.TryGetProperty(field, out _));

    public JsonElement Apply(JsonElement? entry)
    {
        var node = entry is { ValueKind: JsonValueKind.Object } source ? JsonObject.Create(source)! : [];
        if (entry is { } previous && Read(previous).Asset != Asset) {
            foreach (var field in MeshFields) {
                node.Remove(field);
            }
        }
        node["asset"] = Asset;
        node["scale"] = Scale;
        node["yawDegrees"] = YawDegrees;
        return JsonSerializer.SerializeToElement(node);
    }

    /// <summary>The sprite sets that leave this one behind when they are destroyed.</summary>
    public static IEnumerable<string> UsersOfDebris(IReadOnlyDictionary<string, JsonElement> models, string spriteSet) =>
        models.Where(entry => entry.Value.ValueKind == JsonValueKind.Object
            && entry.Value.TryGetProperty("debris", out var debris) && debris.ValueKind == JsonValueKind.String
            && debris.GetString() == spriteSet).Select(entry => entry.Key);

    private static double Number(JsonElement source, string name, double fallback) =>
        source.ValueKind == JsonValueKind.Object && source.TryGetProperty(name, out var value)
            && value.ValueKind == JsonValueKind.Number ? value.GetDouble() : fallback;
}
