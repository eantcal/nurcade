using System.Text.Json;

namespace NuRcade.Editor.Core;

public sealed class EditorMapDocument
{
    public string? SourcePath { get; set; }
    public int WorldVersion { get; set; } = 2;
    public int CellWidth { get; set; } = 512;
    public int CellHeight { get; set; } = 512;
    public int? DefaultWallHeight { get; set; }
    public List<List<EditorMapCell>> Rows { get; } = [];
    public Dictionary<byte, WorldSurfaceMaterial> SurfaceMaterials { get; } = [];
    public Dictionary<byte, WorldWallMaterial> WallMaterials { get; } = [];
    public Dictionary<byte, string> TextureMap { get; } = [];
    /// <summary>Authored texture names, kept only where they differ from the image path.</summary>
    public Dictionary<byte, string> TextureNames { get; } = [];
    public List<string> SpriteSetFiles { get; } = [];
    public List<EditorSpriteInstance> SpriteInstances { get; } = [];

    /// <summary>
    /// Subset of <see cref="SpriteInstances"/> that belongs to the active layer
    /// rather than to the shared, top-level (global) sprite set. The game merges
    /// the top-level sprites with the active layer's sprites, so the editor shows
    /// both at once; this set records which displayed sprites must be written back
    /// to the layer on save instead of to the top-level list.
    /// </summary>
    public HashSet<EditorSpriteInstance> ActiveLayerSprites { get; } = [];
    public Dictionary<string, WorldBlockDefinition> Blocks { get; } =
        new(StringComparer.OrdinalIgnoreCase);
    public List<WorldLayerDefinition> Layers { get; } = [];
    public List<WorldColumn> Columns { get; } = [];
    public WorldLayerDefinition? ActiveLayer => Layers.FirstOrDefault(layer =>
        string.Equals(layer.Id, ActiveLayerId, StringComparison.OrdinalIgnoreCase)) ?? Layers.FirstOrDefault();
    public IReadOnlyList<WorldColumn> ActiveColumns => ActiveLayer is { } layer ? layer.Columns ?? [] : Columns;
    public Dictionary<string, WorldModelAsset> ModelAssets { get; } = new(StringComparer.Ordinal);
    public Dictionary<string, System.Text.Json.JsonElement> SpriteModels { get; } = new(StringComparer.Ordinal);
    public List<WorldModelInstance> Models { get; } = [];
    public IReadOnlyList<WorldModelInstance> ActiveModels => ActiveLayer is { } layer ? layer.Models ?? [] : Models;
    public List<WorldLayerTransition> LayerTransitions { get; } = [];
    public WorldGameGoal? GameGoal { get; set; }
    public JsonElement? Mission { get; set; }
    /// <summary>What the player can listen to, preserved as authored.</summary>
    public JsonElement? Recordings { get; set; }
    public string? ActiveLayerId { get; set; }
    public string? StartLayerId { get; set; }
    public string? LandingIntroModel { get; set; }
    public WorldLandingRamp? LandingIntroRamp { get; set; }
    public List<string>? LandingIntroFittings { get; set; }
    /// <summary>The flight seen from the cabin. The editor only keeps it.</summary>
    public JsonElement? LandingIntroApproach { get; set; }
    public JsonElement? LandingIntroAftermath { get; set; }
    public string? DefaultHorizonImage { get; set; }
    public string? RootHorizonImage { get; set; }
    public bool Panorama360 { get; set; }
    public string? SolarSkyMask { get; set; }
    public List<WorldDarkArea>? DarkAreas { get; set; }
    /// <summary>Mist, preserved as authored.</summary>
    public JsonElement? Haze { get; set; }

    public JsonElement? Clouds { get; set; }

    public JsonElement? SunRays { get; set; }

    public JsonElement? Vapors { get; set; }

    public JsonElement? Beams { get; set; }
    /// <summary>Heights count for sight and shots even without a ramp.</summary>
    public bool? RaisedFloors { get; set; }
    public WorldPlayerStart PlayerStart { get; set; } = new();
    public WorldCombatStats PlayerStats { get; set; } = new();
    public WorldPlayerTurn PlayerTurn { get; set; } = new();
    public WorldMessageLog? MessageLog { get; set; }
    public double Brightness { get; set; } = 1.0;
    public double DepthShading { get; set; } = 100.0;
    public WorldPlayerWeapon? PlayerWeapon { get; set; }
    public WorldPlayerWeapon? UnarmedWeapon { get; set; }
    public List<WorldPlayerWeapon> PlayerWeapons { get; } = [];
    public WorldBackgroundMusic? BackgroundMusic { get; set; }

    public int RowCount => Rows.Count;
    public int ColumnCount => Rows.Count == 0 ? 0 : Rows[0].Count;

    public EditorMapCell? CellAt(int row, int column)
    {
        if (row < 0 || column < 0 || row >= RowCount || column >= ColumnCount) {
            return null;
        }

        return Rows[row][column];
    }

    public bool AddSpriteInstance(EditorSpriteInstance sprite, int row, int column)
    {
        var cell = CellAt(row, column);
        if (cell is null) {
            return false;
        }

        if (!SpriteInstances.Contains(sprite)) {
            SpriteInstances.Add(sprite);
        }

        if (!cell.Sprites.Contains(sprite)) {
            cell.Sprites.Add(sprite);
        }

        return true;
    }

    public bool RemoveSpriteInstance(EditorSpriteInstance sprite)
    {
        var removed = SpriteInstances.Remove(sprite);
        ActiveLayerSprites.Remove(sprite);
        foreach (var row in Rows) {
            foreach (var cell in row) {
                removed = cell.Sprites.Remove(sprite) || removed;
            }
        }

        return removed;
    }

    public bool RelocateSpriteInstance(EditorSpriteInstance sprite)
    {
        if (!SpriteInstances.Contains(sprite)) {
            return false;
        }

        foreach (var row in Rows) {
            foreach (var cell in row) {
                cell.Sprites.Remove(sprite);
            }
        }

        var targetRow = (int)Math.Floor(sprite.YCell);
        var targetColumn = (int)Math.Floor(sprite.XCell);
        var targetCell = CellAt(targetRow, targetColumn);
        if (targetCell is null) {
            return false;
        }

        targetCell.Sprites.Add(sprite);
        return true;
    }
}
