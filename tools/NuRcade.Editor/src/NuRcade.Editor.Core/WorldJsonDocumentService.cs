using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;
using System.Text.Json.Serialization.Metadata;

namespace NuRcade.Editor.Core;

public sealed class WorldJsonLoadResult
{
    public bool Success => Errors.Count == 0 && Document is not null;
    public WorldDocument? Document { get; set; }
    public List<string> Errors { get; } = [];
}

public static class WorldJsonDocumentService
{
    public const string EmptyBlockId = "00";

    private static readonly JsonSerializerOptions ReadOptions = new() {
        PropertyNameCaseInsensitive = true
    };

    private static readonly JsonSerializerOptions WriteOptions = new() {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull,
        TypeInfoResolver = new DefaultJsonTypeInfoResolver {
            Modifiers = { OmitEmptyWorldLayers }
        }
    };

    private static void OmitEmptyWorldLayers(JsonTypeInfo typeInfo)
    {
        if (typeInfo.Type == typeof(WorldDocument)) {
            typeInfo.Properties.Single(property => property.Name == "layers").ShouldSerialize =
                (_, value) => value is List<WorldLayerDefinition> { Count: > 0 };
        }
    }

    public static WorldJsonLoadResult Load(string path)
    {
        var result = new WorldJsonLoadResult();
        if (!File.Exists(path)) {
            result.Errors.Add($"Cannot open world JSON file: {path}");
            return result;
        }

        TryParseAndValidate(File.ReadAllText(path), out var document, out var errors);
        result.Errors.AddRange(errors);
        result.Document = document;
        return result;
    }

    /// <summary>
    /// Parses <paramref name="json"/> into a <see cref="WorldDocument"/> and validates it,
    /// collecting both JSON syntax errors and semantic validation errors. Returns true only
    /// when parsing and validation both succeed; <paramref name="document"/> is non-null
    /// whenever the JSON parsed (even if validation reported problems).
    /// </summary>
    public static bool TryParseAndValidate(
        string json,
        out WorldDocument? document,
        out List<string> errors)
    {
        errors = [];
        document = null;

        WorldDocument? parsed;
        try {
            parsed = JsonSerializer.Deserialize<WorldDocument>(json, ReadOptions);
        }
        catch (JsonException error) {
            errors.Add($"Invalid world JSON: {error.Message}");
            return false;
        }

        if (parsed is null) {
            errors.Add("World JSON is empty.");
            return false;
        }

        Validate(parsed, errors);
        document = parsed;
        return errors.Count == 0;
    }

    public static void Save(WorldDocument document, string path)
    {
        if (document.Version == 3 || document.ModelAssets is not null || document.Models is not null
            || document.Columns is not null || document.Layers.Any(layer => layer.Columns is not null || layer.Models is not null)
            || document.Blocks.Values.Any(block => block.Ramp is not null || block.WallSegments is not null
                || block.Walls.Any(wall => wall.Footprint is not null))) {
            var errors = new List<string>();
            Validate(document, errors);
            if (errors.Count != 0) {
                throw new InvalidDataException(string.Join(Environment.NewLine, errors));
            }
        }
        File.WriteAllText(path, Serialize(document));
    }

    public static string Serialize(WorldDocument document)
    {
        return JsonSerializer.Serialize(document, WriteOptions);
    }

    public static void Validate(WorldDocument document, List<string> errors)
    {
        if (!string.Equals(document.Format, "nurcade.world", StringComparison.Ordinal)) {
            errors.Add($"Unsupported world format: {document.Format}");
        }

        if (document.Version is not (2 or 3)) {
            errors.Add($"Unsupported world version: {document.Version} (expected 2 or 3).");
        }

        foreach (var (id, texture) in document.Textures) {
            if (texture.SurfaceMaterial is { } surface && (document.Version != 3 || texture.WallMaterial != null || surface.Repeat is < 1 or > 8
                || !IsOptionalMaterialTexture(document, id) || surface.NormalTexture is null || surface.ArmTexture is null
                || !IsOptionalMaterialTexture(document, surface.NormalTexture)
                || !IsOptionalMaterialTexture(document, surface.ArmTexture)
                || string.Equals(surface.NormalTexture, surface.ArmTexture, StringComparison.OrdinalIgnoreCase)
                || string.Equals(id, surface.NormalTexture, StringComparison.OrdinalIgnoreCase)
                || string.Equals(id, surface.ArmTexture, StringComparison.OrdinalIgnoreCase))) {
                errors.Add($"Invalid v3 surface material for texture {id}.");
            }
            if (texture.WallMaterial is { } finish && (document.Version != 3
                || finish.Roughness is < 0.07 or > 1 || finish.Relief is < 0 or > 2
                || finish.Panels is < 0 or > 32)) {
                errors.Add($"Invalid v3 wall material for texture {id}.");
            }
        }

        if (document.Grid.Columns <= 0 || document.Grid.Rows <= 0) {
            errors.Add("World grid rows and columns must be positive.");
        }

        if (document.Grid.CellWidth <= 0 || document.Grid.CellDepth <= 0) {
            errors.Add("World grid cell dimensions must be positive.");
        }

        if (document.Grid.DefaultWallHeight <= 0) {
            errors.Add("World grid default wall height must be positive.");
        }

        if (!document.Blocks.ContainsKey(EmptyBlockId)) {
            errors.Add($"World blocks must include an empty block with id '{EmptyBlockId}'.");
        }

        if (document.PlayerStats.MaxHealth <= 0.0) {
            errors.Add("Player max health must be positive.");
        }

        if (document.PlayerStats.Health < 0.0
            || document.PlayerStats.Health > document.PlayerStats.MaxHealth) {
            errors.Add("Player health must stay between zero and max health.");
        }

        if (document.Brightness < 0.05 || document.Brightness > 2.0) {
            errors.Add("World brightness must be between 0.05 and 2.0.");
        }
        if (document.DepthShading < 1.0 || document.DepthShading > 1000.0) {
            errors.Add("World depth shading must be between 1 and 1000.");
        }

        ValidateBackgroundMusic(document.BackgroundMusic, "World", errors);

        foreach (var entry in document.Blocks) {
            ValidateBlock(document, entry.Key, entry.Value, errors);
        }

        if (document.Layers.Count == 0 && document.Cells.Count != document.Grid.Rows) {
            errors.Add("World cell row count does not match grid.rows.");
        }

        ValidateCellMatrix(
            document,
            document.Cells,
            document.Grid,
            "World",
            errors);

        if (document.Layers.Count > 0 && document.Columns is not null) {
            errors.Add("Layered worlds must declare columns inside each layer.");
        }
        ValidateColumns(document, document.Columns, document.Grid, "World", errors);
        if (document.Layers.Count > 0 && document.Models is not null) {
            errors.Add("Layered worlds must declare model placements inside each layer.");
        }
        ValidateDarkAreas(document.DarkAreas, "World", errors);
        ValidateSolarSkyMask(document, document.SolarSkyMask, document.Panorama360, document.DefaultHorizonImage, "World", errors);
        ValidateModelAssets(document, errors);
        foreach (var (spriteSet, entry) in document.SpriteModels ?? []) {
            var model = SpriteModelDefinition.Read(entry);
            if (model.Asset.Length > 0 && document.ModelAssets?.ContainsKey(model.Asset) != true) {
                errors.Add($"Sprite set '{spriteSet}' uses unknown model '{model.Asset}'.");
            }
        }
        ValidateModelPlacements(document, document.Models, document.Grid, "World", errors);

        var layerIds = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var layer in document.Layers) {
            if (string.IsNullOrWhiteSpace(layer.Id)) {
                errors.Add("World layer has no id.");
                continue;
            }

            if (!layerIds.Add(layer.Id)) {
                errors.Add($"World layer id '{layer.Id}' is declared more than once.");
            }

            ValidateBackgroundMusic(layer.BackgroundMusic, $"Layer '{layer.Id}'", errors);
            ValidateDarkAreas(layer.DarkAreas, $"Layer '{layer.Id}'", errors);
            ValidateColumns(document, layer.Columns, layer.Grid ?? document.Grid, $"Layer '{layer.Id}'", errors);
            ValidateSolarSkyMask(document, layer.SolarSkyMask, layer.Panorama360,
                layer.DefaultHorizonImage ?? document.DefaultHorizonImage, $"Layer '{layer.Id}'", errors);
            ValidateModelPlacements(document, layer.Models, layer.Grid ?? document.Grid, $"Layer '{layer.Id}'", errors);

            if (layer.Brightness is < 0.05 or > 2.0) {
                errors.Add($"Layer '{layer.Id}' brightness must be between 0.05 and 2.0.");
            }
            if (layer.DepthShading is < 1.0 or > 1000.0) {
                errors.Add($"Layer '{layer.Id}' depth shading must be between 1 and 1000.");
            }

            ValidateCellMatrix(
                document,
                layer.Cells,
                layer.Grid ?? document.Grid,
                $"Layer '{layer.Id}'",
                errors);
        }

        if (document.Layers.Count > 0) {
            foreach (var selectedLayer in new[] { document.ActiveLayer, document.StartLayer }.Distinct()) {
                if (!string.IsNullOrWhiteSpace(selectedLayer) && !layerIds.Contains(selectedLayer)) {
                    errors.Add($"Selected world layer '{selectedLayer}' does not exist.");
                }
            }

            foreach (var transition in document.LayerTransitions) {
                ValidateLayerTransition(transition, layerIds, errors);
            }

            if (document.GameGoal is not null) {
                var goalLayer = document.Layers.FirstOrDefault(layer =>
                    string.Equals(layer.Id, document.GameGoal.Layer, StringComparison.OrdinalIgnoreCase));
                if (goalLayer is null) {
                    errors.Add($"Game goal references unknown layer '{document.GameGoal.Layer}'.");
                }
                else {
                    var goalGrid = goalLayer.Grid ?? document.Grid;
                    if (document.GameGoal.Row < 0
                        || document.GameGoal.Column < 0
                        || document.GameGoal.Rows < 1
                        || document.GameGoal.Row + (document.GameGoal.Rows ?? 1) > goalGrid.Rows
                        || document.GameGoal.Column >= goalGrid.Columns) {
                        errors.Add(
                            $"Game goal cell ({document.GameGoal.Row},{document.GameGoal.Column}) "
                            + $"is outside layer '{goalLayer.Id}'.");
                    }
                }
            }
        }
        else if (document.GameGoal is not null) {
            errors.Add("Game goal requires a layered world.");
        }
    }

    private static void ValidateSolarSkyMask(WorldDocument document, string? mask, bool panorama,
        string? horizonImage, string label, List<string> errors)
    {
        if (mask is not null && (document.Version != 3 || !panorama || !IsOptionalMaterialTexture(document, mask)
            || (string.IsNullOrWhiteSpace(horizonImage) && !document.Textures.ContainsKey("ff")))) {
            errors.Add($"{label} solar sky mask requires a mapped texture and a 360-degree panorama in a version 3 world.");
        }
    }

    private static void ValidateModelAssets(WorldDocument document, List<string> errors)
    {
        if (document.ModelAssets is not { } assets) {
            return;
        }
        if (document.Version != 3) {
            errors.Add("Model assets require world version 3.");
        }
        foreach (var (name, asset) in assets) {
            if (string.IsNullOrWhiteSpace(name) || asset is null || asset.Vertices is not { Length: >= 3 }
                || asset.Vertices.Any(vertex => vertex is not { Length: 8 } || vertex.Any(value => !float.IsFinite(value)))
                || asset.Indices is not { Length: > 0 } || asset.Indices.Length % 3 != 0
                || asset.Indices.Any(index => index >= asset.Vertices.Length)
                || asset.Texture?.Length != 2
                || !byte.TryParse(asset.Texture, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var key)
                || key is 0 or 0xff || !document.Textures.TryGetValue(asset.Texture, out var texture)
                || (string.IsNullOrWhiteSpace(texture.File) && string.IsNullOrWhiteSpace(texture.Name))) {
                errors.Add($"Model asset '{name}' has invalid geometry or texture.");
            }
            if (asset?.Material is { } material
                && (!(material.Metallic is >= 0 and <= 1) || !(material.Roughness is >= 0 and <= 1)
                    || !(material.PanoramaReflection is >= 0 and <= 1)
                    || !IsOptionalMaterialTexture(document, material.MetallicRoughnessTexture)
                    || !IsOptionalMaterialTexture(document, material.NormalTexture)
                    || !IsOptionalMaterialTexture(document, material.EmissiveTexture)
                    || !IsValidInstruments(document, material))) {
                errors.Add($"Model asset '{name}' has an invalid PBR material.");
            }
            if (asset?.Walkway is { } walkway && !IsValidWalkway(walkway)) {
                errors.Add($"Model asset '{name}' has an invalid walkway.");
            }
            if (asset?.Flames is { } flames && !flames.All(IsValidFlame)) {
                errors.Add($"Model asset '{name}' has invalid flames.");
            }
            if (asset?.Falls is { } falls && !falls.All(IsValidFall)) {
                errors.Add($"Model asset '{name}' has invalid falls.");
            }
        }
    }

    private static bool IsValidInstruments(WorldDocument document, WorldModelMaterial material) =>
        material.Instruments is not { } instruments
        || (!string.IsNullOrEmpty(material.EmissiveTexture)
            && instruments["texture"] is JsonValue parts && parts.TryGetValue(out string? key)
            && !string.IsNullOrEmpty(key) && IsOptionalMaterialTexture(document, key)
            && instruments["displays"] is JsonArray { Count: > 0 });

    private static bool IsValidFlame(WorldModelFlame? flame) =>
        flame is { Base.Length: 3, Tip.Length: 3, Width: > 0 } && float.IsFinite(flame.Width)
        && flame.Base.All(float.IsFinite) && flame.Tip.All(float.IsFinite) && !flame.Base.SequenceEqual(flame.Tip);

    private static bool IsValidFall(WorldModelFall? fall) =>
        fall is { From.Length: 3, To.Length: 3, Width: > 0 } && float.IsFinite(fall.Width)
        && fall.From.All(float.IsFinite) && fall.To.All(float.IsFinite) && fall.From[1] > fall.To[1];

    // The renderer takes no more than this.
    private const int MaxDarkAreas = 8;

    private static void ValidateDarkAreas(List<WorldDarkArea>? areas, string label, List<string> errors)
    {
        if (areas is not null && (areas.Count > MaxDarkAreas || areas.Any(area => area is null || area.XCell < 0
                || area.YCell < 0 || area.Columns <= 0 || area.Rows <= 0 || area.Light is < 0 or > 1))) {
            errors.Add($"{label} dark areas need a position, a size and a light from 0 to 1, and are at most {MaxDarkAreas}.");
        }
    }

    public static bool IsValidWalkway(WorldModelWalkway walkway) =>
        walkway.Floors is { Length: > 0 } && walkway.Walls is not null
        && walkway.Floors.All(floor => floor is { Length: 6 } && floor.All(float.IsFinite)
            && floor[0] < floor[1] && floor[2] > 0 && floor[3] > 0 && floor[4] >= 0 && floor[5] >= 0)
        && walkway.Walls.All(wall => wall is { Length: 4 } && wall.All(float.IsFinite)
            && (wall[0] != wall[2] || wall[1] != wall[3]));

    private static bool IsOptionalMaterialTexture(WorldDocument document, string? id)
    {
        return id is null || (id.Length == 2
            && byte.TryParse(id, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var key)
            && key is not (0 or 0xff) && document.Textures.TryGetValue(id, out var texture)
            && (!string.IsNullOrWhiteSpace(texture.File) || !string.IsNullOrWhiteSpace(texture.Name)));
    }

    private static void ValidateModelPlacements(
        WorldDocument document, List<WorldModelInstance>? models, WorldGridDefinition grid, string label, List<string> errors)
    {
        if (models is null) {
            return;
        }
        if (document.Version != 3) {
            errors.Add($"{label} models require world version 3.");
        }
        foreach (var model in models) {
            if (model is null || string.IsNullOrWhiteSpace(model.Asset) || document.ModelAssets?.ContainsKey(model.Asset) != true
                || !(model.Backdrop ? double.IsFinite(model.XCell) && double.IsFinite(model.YCell) :
                    model.XCell >= 0 && model.XCell < grid.Columns && model.YCell >= 0 && model.YCell < grid.Rows)
                || !double.IsFinite(model.YawDegrees) || !(model.ScaleCells > 0 && double.IsFinite(model.ElevationCells)
                    && model.ScaleCells + model.ElevationCells <= float.MaxValue / grid.CellDepth)) {
                errors.Add($"{label} has an invalid model placement or transform.");
            }
            if (model?.Light is { } light && !light.IsValid(grid.CellDepth)) {
                errors.Add($"{label} model '{model.Asset}' has an invalid point light.");
            }
        }
    }

    private static void ValidateColumns(
        WorldDocument document,
        List<WorldColumn>? columns,
        WorldGridDefinition grid,
        string label,
        List<string> errors)
    {
        if (columns is null) {
            return;
        }
        if (document.Version != 3) {
            errors.Add($"{label} columns require world version 3.");
        }
        for (var index = 0; index < columns.Count; ++index) {
            var column = columns[index];
            if (column is null || !(column.XCell >= 0 && column.XCell < grid.Columns
                                    && column.YCell >= 0 && column.YCell < grid.Rows)
                || column.Radius <= 0 || column.Height <= 0
                || column.Texture?.Length != 2
                || !byte.TryParse(column.Texture, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var key)
                || key is 0 or 0xff || !document.Textures.TryGetValue(column.Texture, out var texture)
                || (string.IsNullOrWhiteSpace(texture.File) && string.IsNullOrWhiteSpace(texture.Name))) {
                errors.Add($"{label} column {index + 1} needs a center inside the grid, positive radius and height, and a mapped opaque texture.");
            }
        }
    }

    private static void ValidateCellMatrix(
        WorldDocument document,
        List<List<string>> cells,
        WorldGridDefinition grid,
        string label,
        List<string> errors)
    {
        if (cells.Count == 0) {
            return;
        }

        if (cells.Count != grid.Rows) {
            errors.Add($"{label} cell row count does not match grid.rows.");
        }

        for (var row = 0; row < cells.Count; ++row) {
            if (cells[row].Count != grid.Columns) {
                errors.Add($"{label} cell row {row} does not match grid.columns.");
            }

            for (var column = 0; column < cells[row].Count; ++column) {
                var blockId = cells[row][column];
                if (string.IsNullOrWhiteSpace(blockId)) {
                    errors.Add($"{label} cell ({row},{column}) has no block id.");
                    continue;
                }

                if (!document.Blocks.ContainsKey(blockId)) {
                    errors.Add($"{label} cell ({row},{column}) references unknown block id '{blockId}'.");
                }
            }
        }
    }

    private static void ValidateLayerTransition(
        WorldLayerTransition transition,
        HashSet<string> layerIds,
        List<string> errors)
    {
        if (!layerIds.Contains(transition.FromLayer)) {
            errors.Add($"Layer transition references unknown source layer '{transition.FromLayer}'.");
        }

        if (!layerIds.Contains(transition.ToLayer)) {
            errors.Add($"Layer transition references unknown target layer '{transition.ToLayer}'.");
        }

        if (transition.AutomaticSeconds is <= 0.0) {
            errors.Add("Layer transition automatic seconds must be positive.");
        }

        if (transition.Passage is { } passage && (passage.Rows <= 0 || passage.Columns <= 0)) {
            errors.Add("Layer transition passage needs its cells.");
        }

        if (transition.AutomaticSeconds is null && transition.Passage is null && string.IsNullOrWhiteSpace(transition.EffectiveTriggerBlockId)) {
            errors.Add("Layer transition has no trigger block id.");
        }

        if (transition.Trigger is not null
            && ((transition.Trigger.Row is null) != (transition.Trigger.Column is null))) {
            errors.Add("Layer transition trigger row and column must be specified together.");
        }

        if (transition.WaitSeconds < 0.0) {
            errors.Add("Layer transition wait seconds must not be negative.");
        }
    }

    private static void ValidateBackgroundMusic(
        WorldBackgroundMusic? music,
        string label,
        List<string> errors)
    {
        if (music is null || !music.Enabled) {
            return;
        }

        if (music.VolumePercent < 0 || music.VolumePercent > 100) {
            errors.Add($"{label} background music volume must be between 0 and 100.");
        }

        if (string.IsNullOrWhiteSpace(music.File)) {
            errors.Add($"{label} background music is enabled but has no file.");
        }
    }

    private static void ValidateBlock(
        WorldDocument document,
        string blockId,
        WorldBlockDefinition block,
        List<string> errors)
    {
        if (block.LegacyPackedCell is { Length: > 0 } packed
            && (packed.Length > 16 || packed.Any(character => !Uri.IsHexDigit(character)))) {
            errors.Add($"Block '{blockId}' has an invalid legacyPackedCell.");
        }
        ValidateSurface(document, block.Floor, blockId, "floor", errors);
        ValidateSurface(document, block.Ceiling, blockId, "ceiling", errors);
        if (block.Floor?.FootstepMaterial is { } material && !WorldSurface.FootstepMaterials.Contains(material)) {
            errors.Add($"Block '{blockId}' has an unknown floor footstepMaterial.");
        }
        if (block.Ramp is { } ramp) {
            if (document.Version != 3) {
                errors.Add($"Block '{blockId}' ramp requires world version 3.");
            }
            if (!IsKnownFace(ramp.Uphill) || ramp.Rise <= 0 || block.Floor is not { } floor
                || floor.Height > int.MaxValue - ramp.Rise || floor.Texture?.Length != 2
                || !byte.TryParse(floor.Texture, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var key)
                || key is 0 or 0xff || !document.Textures.TryGetValue(floor.Texture, out var texture)
                || (string.IsNullOrWhiteSpace(texture.File) && string.IsNullOrWhiteSpace(texture.Name))) {
                errors.Add($"Block '{blockId}' ramp requires a textured floor, a cardinal uphill direction and a valid positive rise.");
            }
        }
        ValidateDoor(document, block.Door, blockId, errors);
        ValidateBlockAnimations(document, block, blockId, errors);

        if (block.WallSegments is not null && document.Version != 3) {
            errors.Add($"Block '{blockId}' wallSegments requires world version 3.");
        }
        foreach (var segment in block.WallSegments ?? []) {
            if (segment is null || !segment.HasValidGeometry()) {
                errors.Add($"Block '{blockId}' has an invalid wall segment.");
            }
            else if (segment.Texture?.Length != 2
                || !byte.TryParse(segment.Texture, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var texture)
                || texture is 0 or 0xff
                || !document.Textures.ContainsKey(segment.Texture)) {
                errors.Add($"Block '{blockId}' references invalid wall segment texture '{segment.Texture}'.");
            }
        }

        foreach (var wall in block.Walls) {
            if (string.IsNullOrWhiteSpace(wall.Texture)
                && (wall.FaceTextures is null || wall.FaceTextures.Count == 0)) {
                errors.Add($"Block '{blockId}' has a wall with no texture.");
            }
            else if (!string.IsNullOrWhiteSpace(wall.Texture)
                && !document.Textures.ContainsKey(wall.Texture)) {
                errors.Add($"Block '{blockId}' references unknown wall texture '{wall.Texture}'.");
            }

            if (wall.FaceTextures is not null) {
                foreach (var faceTexture in wall.FaceTextures) {
                    if (!IsKnownFace(faceTexture.Key)) {
                        errors.Add($"Block '{blockId}' references unknown wall face '{faceTexture.Key}'.");
                    }
                    else if (string.IsNullOrWhiteSpace(faceTexture.Value)) {
                        errors.Add($"Block '{blockId}' has an empty {faceTexture.Key} wall texture.");
                    }
                    else if (!document.Textures.ContainsKey(faceTexture.Value)) {
                        errors.Add(
                            $"Block '{blockId}' references unknown {faceTexture.Key} wall texture '{faceTexture.Value}'.");
                    }
                }
            }

            if (wall.Footprint is { } footprint && (document.Version != 3 || !footprint.IsValid())) {
                errors.Add($"Block '{blockId}' has an invalid wall footprint or requires version 3.");
            }
            if (wall.Top <= wall.Bottom) {
                errors.Add($"Block '{blockId}' has an invalid wall span.");
            }
        }
    }

    private static void ValidateBlockAnimations(
        WorldDocument document,
        WorldBlockDefinition block,
        string blockId,
        List<string> errors)
    {
        if (block.Animations is null) {
            return;
        }

        for (var index = 0; index < block.Animations.Count; ++index) {
            var animation = block.Animations[index];
            var label = string.IsNullOrWhiteSpace(animation.Name)
                ? $"#{index}"
                : $"'{animation.Name}'";

            if (string.IsNullOrWhiteSpace(animation.Name)) {
                errors.Add($"Block '{blockId}' has an unnamed animation at index {index}.");
            }

            if (!IsKnownAnimationTarget(animation.Target)) {
                errors.Add($"Block '{blockId}' animation {label} has unknown target '{animation.Target}'.");
            }

            if (animation.FrameDurationMs <= 0.0) {
                errors.Add($"Block '{blockId}' animation {label} has a non-positive frame duration.");
            }

            if (animation.Frames.Count == 0) {
                errors.Add($"Block '{blockId}' animation {label} has no frames.");
            }

            if (AnimationTargetsWall(animation.Target)) {
                if (animation.WallIndex is null
                    || animation.WallIndex.Value < 0
                    || animation.WallIndex.Value >= block.Walls.Count) {
                    errors.Add($"Block '{blockId}' animation {label} references an invalid wall index.");
                }

                if (!IsKnownAnimationFace(animation.Face)) {
                    errors.Add($"Block '{blockId}' animation {label} references unknown wall face '{animation.Face}'.");
                }
            }

            foreach (var frame in animation.Frames) {
                if (string.IsNullOrWhiteSpace(frame)) {
                    errors.Add($"Block '{blockId}' animation {label} has an empty frame texture.");
                }
                else if (!document.Textures.ContainsKey(frame)) {
                    errors.Add($"Block '{blockId}' animation {label} references unknown frame texture '{frame}'.");
                }
            }
        }
    }

    private static void ValidateDoor(
        WorldDocument document,
        WorldDoorDefinition? door,
        string blockId,
        List<string> errors)
    {
        if (door is null) {
            return;
        }

        if (door.TriggerDistanceCells < 0.0) {
            errors.Add($"Block '{blockId}' has a negative door trigger distance.");
        }

        if (door.OpenTimeSeconds <= 0.0) {
            errors.Add($"Block '{blockId}' has a non-positive door open time.");
        }

        if (door.CloseDelaySeconds < 0.0) {
            errors.Add($"Block '{blockId}' has a negative door close delay.");
        }

        foreach (var frame in door.Frames) {
            if (string.IsNullOrWhiteSpace(frame)) {
                errors.Add($"Block '{blockId}' has an empty door frame texture.");
            }
            else if (!document.Textures.ContainsKey(frame)) {
                errors.Add($"Block '{blockId}' references unknown door frame texture '{frame}'.");
            }
        }

        if (door.LockedOverlays is not null) {
            foreach (var overlay in door.LockedOverlays) {
                if (string.IsNullOrWhiteSpace(overlay.Key)) {
                    errors.Add($"Block '{blockId}' has an empty door locked overlay key.");
                }
                else if (string.IsNullOrWhiteSpace(overlay.Value)) {
                    errors.Add($"Block '{blockId}' has an empty locked overlay texture for key '{overlay.Key}'.");
                }
                else if (!document.Textures.ContainsKey(overlay.Value)) {
                    errors.Add(
                        $"Block '{blockId}' references unknown locked overlay texture '{overlay.Value}' for key '{overlay.Key}'.");
                }
            }
        }
    }

    private static bool IsKnownFace(string face)
    {
        return string.Equals(face, "north", StringComparison.OrdinalIgnoreCase)
            || string.Equals(face, "east", StringComparison.OrdinalIgnoreCase)
            || string.Equals(face, "south", StringComparison.OrdinalIgnoreCase)
            || string.Equals(face, "west", StringComparison.OrdinalIgnoreCase);
    }

    private static bool IsKnownAnimationTarget(string target)
    {
        return string.Equals(target, "block", StringComparison.OrdinalIgnoreCase)
            || string.Equals(target, "floor", StringComparison.OrdinalIgnoreCase)
            || string.Equals(target, "ceiling", StringComparison.OrdinalIgnoreCase)
            || string.Equals(target, "wall", StringComparison.OrdinalIgnoreCase)
            || string.Equals(target, "wallOverlay", StringComparison.OrdinalIgnoreCase)
            || string.Equals(target, "overlay", StringComparison.OrdinalIgnoreCase)
            || string.Equals(target, "door", StringComparison.OrdinalIgnoreCase);
    }

    private static bool AnimationTargetsWall(string target)
    {
        return string.Equals(target, "wall", StringComparison.OrdinalIgnoreCase)
            || string.Equals(target, "wallOverlay", StringComparison.OrdinalIgnoreCase)
            || string.Equals(target, "overlay", StringComparison.OrdinalIgnoreCase);
    }

    private static bool IsKnownAnimationFace(string face)
    {
        return string.Equals(face, "all", StringComparison.OrdinalIgnoreCase)
            || IsKnownFace(face);
    }

    private static void ValidateSurface(
        WorldDocument document,
        WorldSurface? surface,
        string blockId,
        string surfaceName,
        List<string> errors)
    {
        if (surface is null || string.IsNullOrWhiteSpace(surface.Texture)) {
            return;
        }

        if (!document.Textures.ContainsKey(surface.Texture)) {
            errors.Add($"Block '{blockId}' references unknown {surfaceName} texture '{surface.Texture}'.");
        }
    }
}
