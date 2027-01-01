using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;

namespace NuRcade.Editor.Core;

public sealed class WorldDocument
{
    public string Format { get; set; } = "nurcade.world";
    public int Version { get; set; } = 2;
    public string Name { get; set; } = string.Empty;
    public WorldGridDefinition Grid { get; set; } = new();
    public WorldPlayerStart PlayerStart { get; set; } = new();
    public WorldCombatStats PlayerStats { get; set; } = new();
    public WorldPlayerTurn PlayerTurn { get; set; } = new();
    public WorldMessageLog? MessageLog { get; set; }
    public double Brightness { get; set; } = 1.0;
    public double DepthShading { get; set; } = 100.0;
    public string TextureRoot { get; set; } = ".";
    public string? DefaultHorizonImage { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool Panorama360 { get; set; }
    public string? SolarSkyMask { get; set; }
    public WorldPlayerWeapon? PlayerWeapon { get; set; }
    /// <summary>In use while the player has no weapon.</summary>
    public WorldPlayerWeapon? UnarmedWeapon { get; set; }
    public List<WorldPlayerWeapon> PlayerWeapons { get; set; } = [];
    public WorldBackgroundMusic? BackgroundMusic { get; set; }
    public string? ActiveLayer { get; set; }
    public string? StartLayer { get; set; }
    public string? LandingIntroModel { get; set; }
    public WorldLandingRamp? LandingIntroRamp { get; set; }
    public List<string>? LandingIntroFittings { get; set; }
    /// <summary>The flight seen from the cabin. The editor only keeps it.</summary>
    public JsonElement? LandingIntroApproach { get; set; }
    public JsonElement? LandingIntroAftermath { get; set; }
    public Dictionary<string, WorldTextureDefinition> Textures { get; set; } =
        new(StringComparer.OrdinalIgnoreCase);
    public Dictionary<string, WorldBlockDefinition> Blocks { get; set; } =
        new(StringComparer.OrdinalIgnoreCase);
    public List<List<string>> Cells { get; set; } = [];
    public List<WorldColumn>? Columns { get; set; }
    public Dictionary<string, WorldModelAsset>? ModelAssets { get; set; }
    /// <summary>Models drawn instead of sprite sets, preserved as authored.</summary>
    public Dictionary<string, JsonElement>? SpriteModels { get; set; }
    public List<WorldModelInstance>? Models { get; set; }
    public List<WorldDarkArea>? DarkAreas { get; set; }
    /// <summary>Mist, preserved as authored.</summary>
    public JsonElement? Haze { get; set; }

    public JsonElement? Clouds { get; set; }

    public JsonElement? SunRays { get; set; }

    public JsonElement? Vapors { get; set; }

    public JsonElement? Beams { get; set; }
    /// <summary>Heights count for sight and shots even without a ramp.</summary>
    public bool? RaisedFloors { get; set; }
    public List<WorldLayerDefinition> Layers { get; set; } = [];
    public List<WorldLayerTransition> LayerTransitions { get; set; } = [];
    public WorldGameGoal? GameGoal { get; set; }
    /// <summary>The story around the goal, preserved as authored.</summary>
    public JsonElement? Mission { get; set; }
    /// <summary>What the player can listen to, preserved as authored.</summary>
    public JsonElement? Recordings { get; set; }
    public List<string> SpriteSets { get; set; } = [];
    public List<EditorSpriteInstance> SpriteInstances { get; set; } = [];
}

public sealed class WorldGridDefinition
{
    public int Columns { get; set; }
    public int Rows { get; set; }
    public int CellWidth { get; set; } = 512;
    public int CellDepth { get; set; } = 512;
    public int DefaultWallHeight { get; set; } = 512;
}

public sealed class WorldPlayerStart
{
    public double XCell { get; set; } = 1.5;
    public double YCell { get; set; } = 1.5;
    public double FacingDegrees { get; set; }
}

public sealed class WorldLayerDefinition
{
    public string Id { get; set; } = string.Empty;
    public string Name { get; set; } = string.Empty;
    public double? Brightness { get; set; }
    public double? DepthShading { get; set; }
    public WorldGridDefinition? Grid { get; set; }
    public WorldPlayerStart? PlayerStart { get; set; }
    public WorldPlayerTurn? PlayerTurn { get; set; }
    public WorldMessageLog? MessageLog { get; set; }
    public string? DefaultHorizonImage { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool Panorama360 { get; set; }
    public string? SolarSkyMask { get; set; }
    public WorldBackgroundMusic? BackgroundMusic { get; set; }
    public List<List<string>> Cells { get; set; } = [];
    public List<EditorSpriteInstance> SpriteInstances { get; set; } = [];
    public List<WorldColumn>? Columns { get; set; }
    public List<WorldModelInstance>? Models { get; set; }
    public List<WorldDarkArea>? DarkAreas { get; set; }
    /// <summary>Mist, preserved as authored.</summary>
    public JsonElement? Haze { get; set; }

    public JsonElement? Clouds { get; set; }

    public JsonElement? SunRays { get; set; }

    public JsonElement? Vapors { get; set; }

    public JsonElement? Beams { get; set; }
    /// <summary>Heights count for sight and shots even without a ramp.</summary>
    public bool? RaisedFloors { get; set; }
}

public sealed record WorldModelAsset
{
    public string Texture { get; init; } = string.Empty;
    public WorldModelMaterial? Material { get; init; }
    public WorldModelWalkway? Walkway { get; init; }
    public WorldModelFlame[]? Flames { get; init; }
    public WorldModelFall[]? Falls { get; init; }
    // Each vertex stores position, normal, and UV in that order.
    public float[][] Vertices { get; init; } = [];
    public uint[] Indices { get; init; } = [];
}

// Fire that moves, from its base to its tip. The sizes are fractions of the scale.
public sealed record WorldModelFlame
{
    public float[] Base { get; init; } = [];
    public float[] Tip { get; init; } = [];
    public float Width { get; init; }
    public bool Steady { get; init; }
}

// Water that falls from one point to another. The sizes are fractions of the scale.
public sealed record WorldModelFall
{
    public float[] From { get; init; } = [];
    public float[] To { get; init; } = [];
    public float Width { get; init; }
}

/// <summary>A part of a level where little light arrives. A light of 0 leaves only the lamps and the flashlight.</summary>
public sealed record WorldDarkArea
{
    public double XCell { get; init; }
    public double YCell { get; init; }
    public double Columns { get; init; }
    public double Rows { get; init; }
    public double Light { get; init; } = 0.1;
}

public sealed record WorldLiquid
{
    public double FlowEast { get; init; }
    public double FlowSouth { get; init; }
    public double DamagePerSecond { get; init; }
}

public sealed record WorldModelWalkway
{
    public float[][] Floors { get; init; } = [];
    public float[][] Walls { get; init; } = [];
}

public sealed record WorldLandingRamp
{
    public string Asset { get; init; } = string.Empty;
    public WorldPlayerStart? Camera { get; init; }
    public WorldLandingHinge? Hinge { get; init; }
}

public sealed record WorldLandingHinge
{
    public double HeightFraction { get; init; }
    public double ForwardFraction { get; init; }
    public double ClosedDegrees { get; init; }
}

public sealed record WorldModelMaterial
{
    public double Metallic { get; init; }
    public double Roughness { get; init; } = 1;
    public string? MetallicRoughnessTexture { get; init; }
    public string? NormalTexture { get; init; }
    public string? EmissiveTexture { get; init; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public double PanoramaReflection { get; init; }
    // Moving displays painted over the emissive texture. The editor only keeps them.
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public JsonObject? Instruments { get; init; }
}

public sealed record WorldModelInstance
{
    public string Asset { get; init; } = string.Empty;
    [JsonRequired]
    public double XCell { get; set; }
    [JsonRequired]
    public double YCell { get; set; }
    public double YawDegrees { get; set; }
    public double ScaleCells { get; set; } = 1;
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public double ElevationCells { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool Collision { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool Backdrop { get; set; }
    // The leaf of a hinged door turns by this angle with the door of its cell.
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public double SwingDegrees { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool SwingsOneWay { get; set; }
    // The cell of the door, when the hinge is in another one. The editor only keeps it.
    public JsonElement? Door { get; set; }
    // Farther away the model is not drawn. Zero means always.
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public double VisibleCells { get; set; }
    // What is left of it underfoot. The editor only keeps it.
    public JsonElement? Crush { get; set; }
    public WorldModelLight? Light { get; set; }
}

public sealed record WorldModelLight
{
    public bool Enabled { get; init; } = true;
    public string Color { get; init; } = "#FFCE90";
    public double RangeCells { get; init; } = 3;
    public double Intensity { get; init; } = 1;
    public double HeightFraction { get; init; } = 0.86;

    public static bool TryParseRgb(string? value, out uint rgb)
    {
        rgb = 0;
        return value is { Length: 7 } && value[0] == '#'
            && uint.TryParse(value.AsSpan(1), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out rgb);
    }

    public bool IsValid(int cellDepth) =>
        TryParseRgb(Color, out _) && cellDepth > 0 && RangeCells > 0 && RangeCells <= (double)float.MaxValue / cellDepth
        && Intensity >= 0 && Intensity <= float.MaxValue && HeightFraction is >= 0 and <= 1;
}

public sealed record WorldColumn
{
    [JsonRequired]
    public double XCell { get; set; }
    [JsonRequired]
    public double YCell { get; set; }
    public int Radius { get; set; }
    public int Height { get; set; }
    public string Texture { get; set; } = string.Empty;
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool Collision { get; set; }
}

public sealed class WorldLayerTransition
{
    public string FromLayer { get; set; } = string.Empty;
    public string ToLayer { get; set; } = string.Empty;
    public string? RequiredKey { get; set; }

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public string? TriggerBlockId { get; set; }

    public WorldLayerTransitionTrigger? Trigger { get; set; }
    public double WaitSeconds { get; set; } = 1.5;

    /// <summary>The level moves on by itself after this time, like a train. It needs no trigger.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public double? AutomaticSeconds { get; set; }

    /// <summary>A corridor that both levels show. Its door closes behind the player. It needs no trigger.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public WorldPassage? Passage { get; set; }

    public WorldPlayerStart? TargetPlayerStart { get; set; }

    [JsonIgnore]
    public string EffectiveTriggerBlockId =>
        !string.IsNullOrWhiteSpace(TriggerBlockId)
            ? TriggerBlockId!
            : Trigger?.BlockId ?? string.Empty;
}

public sealed record WorldPassage(
    int Row, int Column, int Rows, int Columns, WorldPassageCell? Entrance, WorldPassageCell? Arrival);

public sealed record WorldPassageCell(int Row, int Column);

public sealed class WorldGameGoal
{
    public string Layer { get; set; } = string.Empty;
    public int Row { get; set; }
    /// <summary>The goal covers this many rows, one when absent.</summary>
    public int? Rows { get; set; }
    public int Column { get; set; }
    public string? RequiredKey { get; set; }
}

public sealed class WorldLayerTransitionTrigger
{
    public string BlockId { get; set; } = string.Empty;

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? Row { get; set; }

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? Column { get; set; }
}

public sealed class WorldCombatStats
{
    public double MaxHealth { get; set; } = 100.0;
    public double Health { get; set; } = 100.0;
}

/// <summary>
/// Progressive player-turn feel (degrees/second). Consumed by the engine's WorldJsonLoader
/// (<c>playerTurn</c> object); keep the defaults in sync with WorldMap / nuRCADE.cpp.
/// </summary>
public sealed class WorldPlayerTurn
{
    public double BaseDegreesPerSecond { get; set; } = 90.0;
    public double MaxDegreesPerSecond { get; set; } = 300.0;
    public double AccelerationDegreesPerSecondSquared { get; set; } = 360.0;
}

public sealed record WorldMessageLog
{
    public bool? Enabled { get; init; }
    public int? MaxLines { get; init; }
    public string? KeyPickup { get; init; }
    public string? AmmoPickup { get; init; }
    public string? HealthPickup { get; init; }
    public string? MapUnlocked { get; init; }
    public string? MapActorsUnlocked { get; init; }
    public string? WeaponReload { get; init; }
    public string? ItemPickup { get; init; }
}

public sealed class WorldPlayerWeapon
{
    public string File { get; set; } = string.Empty;
    public bool Visible { get; set; } = true;
    public bool Unlocked { get; set; } = true;
    public double ScreenHeightFraction { get; set; }

    /// <summary>Rounds at the first pickup. Without it, the weapon decides.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? InitialAmmo { get; set; }
}

public sealed class WorldBackgroundMusic
{
    public string File { get; set; } = string.Empty;
    public bool Enabled { get; set; } = true;
    public bool Loop { get; set; } = true;
    public int VolumePercent { get; set; } = 80;
}

public sealed record WorldSurfaceMaterial(string NormalTexture, string ArmTexture, int Repeat = 1);

public sealed record WorldWallMaterial(double Roughness, double Relief, int Panels);

public sealed class WorldTextureDefinition
{
    public WorldSurfaceMaterial? SurfaceMaterial { get; set; }
    public WorldWallMaterial? WallMaterial { get; set; }
    public string Name { get; set; } = string.Empty;
    public string File { get; set; } = string.Empty;
}

public sealed class WorldBlockDefinition
{
    public string Name { get; set; } = string.Empty;
    public string? LegacyPackedCell { get; set; }
    public WorldSurface? Floor { get; set; }
    public WorldRamp? Ramp { get; set; }
    public WorldSurface? Ceiling { get; set; }
    public List<WorldWallSpan> Walls { get; set; } = [];
    public List<WorldWallSegment>? WallSegments { get; set; }
    public WorldDoorDefinition? Door { get; set; }
    public List<WorldBlockAnimationDefinition>? Animations { get; set; }
    public string? HorizonImage { get; set; }
}

public sealed record WorldRamp
{
    public required string Uphill { get; set; }
    public required int Rise { get; set; }

    // Drawn as a staircase when it is not 0.
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public int Steps { get; set; }

    public double HeightOffset(double x, double y) => Uphill?.ToLowerInvariant() switch {
        "north" => Rise * (1 - y),
        "east" => Rise * x,
        "south" => Rise * y,
        "west" => Rise * (1 - x),
        _ => 0
    };
}

public sealed class WorldWallSegment
{
    public required double[] From { get; init; }
    public required double[] To { get; init; }
    public required int Bottom { get; set; }
    public required int Top { get; set; }
    public required string Texture { get; set; }

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool Collision { get; set; }

    // The part of the image from one end to the other and from the top to the bottom.
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public double[]? U { get; set; }
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public double[]? V { get; set; }

    public bool HasValidGeometry() =>
        From is { Length: 2 } && To is { Length: 2 }
        && From.All(coordinate => coordinate is >= 0 and <= 1)
        && To.All(coordinate => coordinate is >= 0 and <= 1)
        && ((float)From[0] != (float)To[0] || (float)From[1] != (float)To[1])
        && Top > Bottom
        && (U is null || (U.Length == 2 && U.All(double.IsFinite)))
        && (V is null || (V.Length == 2 && V.All(double.IsFinite)));

    public WorldWallSegment Clone() => new() {
        From = [.. From], To = [.. To], Bottom = Bottom, Top = Top,
        Texture = Texture, Collision = Collision, U = U?.ToArray(), V = V?.ToArray()
    };
}

public sealed class WorldDoorDefinition
{
    public bool Enabled { get; set; } = true;
    public bool BlocksWhenClosed { get; set; } = true;

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public string? RequiredKey { get; set; }

    public double TriggerDistanceCells { get; set; } = 1.25;
    public double OpenTimeSeconds { get; set; } = 0.45;
    public double CloseDelaySeconds { get; set; } = 1.0;
    public string? OpenSound { get; set; }

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public int OpenSoundVolumePercent { get; set; }

    public List<string> Frames { get; set; } = [];

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public Dictionary<string, string>? LockedOverlays { get; set; }
}

public sealed class WorldBlockAnimationDefinition
{
    public string Name { get; set; } = string.Empty;
    public string Target { get; set; } = "wall";

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? WallIndex { get; set; }

    public string Face { get; set; } = "all";
    public double FrameDurationMs { get; set; } = 120.0;
    public bool Loop { get; set; } = true;
    public List<string> Frames { get; set; } = [];
}

public sealed class WorldSurface
{
    public static IReadOnlyList<string> FootstepMaterials { get; } = ["auto", "stone", "tile", "metal", "wood", "silent"];
    public string Texture { get; set; } = string.Empty;
    public int Height { get; set; }

    /// <summary>What shows where the floor is higher than the next one. Empty repeats the floor.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public string? SideTexture { get; set; }

    public string? FootstepMaterial { get; set; }
    /// <summary>Water, or worse, that runs over the floor.</summary>
    public WorldLiquid? Liquid { get; set; }
}

public sealed record WorldWallFootprint(double MinX, double MinZ, double MaxX, double MaxZ)
{
    public bool IsValid() => MinX >= 0 && MinZ >= 0 && MinX < MaxX && MinZ < MaxZ && MaxX <= 1 && MaxZ <= 1;
}

public sealed class WorldWallSpan
{
    public string Kind { get; set; } = "solid";
    public string Texture { get; set; } = string.Empty;

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public Dictionary<string, string>? FaceTextures { get; set; }

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public Dictionary<string, bool>? FacesEnabled { get; set; }

    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public string? InteriorTexture { get; set; }
    public WorldWallFootprint? Footprint { get; set; }

    public int Bottom { get; set; }
    public int Top { get; set; } = 512;

    [JsonPropertyOrder(50)]
    public bool Collision { get; set; } = true;

    [JsonPropertyOrder(51)]
    public bool Passable
    {
        get => !Collision;
        set => Collision = !value;
    }

    /// <summary>Shots crack it. A transparent pane above a sill falls to pieces.</summary>
    [JsonPropertyOrder(52)]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
    public bool Glass { get; set; }
}
