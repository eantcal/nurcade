using System.ComponentModel;
using System.Globalization;
using System.Text.Json;
using NuRcade.Editor.Core;

namespace NuRcade.Editor;

public sealed class ModelInstanceViewModel(WorldModelInstance model, EditorMapDocument document, Action changed)
    : INotifyPropertyChanged
{
    private static readonly WorldModelLight DefaultLight = new();
    private WorldModelLight Light => model.Light ?? DefaultLight;
    private WorldModelAsset ModelAsset => document.ModelAssets[model.Asset];
    private WorldModelMaterial Material => ModelAsset.Material ?? new();
    private static readonly JsonSerializerOptions WalkwayJsonOptions = new() {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        PropertyNameCaseInsensitive = true,
        WriteIndented = true
    };
    public event PropertyChangedEventHandler? PropertyChanged;
    internal WorldModelInstance Instance => model;
    public string Asset => model.Asset;

    internal void NotifyTransformChanged()
    {
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(XCell)));
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(YCell)));
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(YawDegrees)));
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(ScaleCells)));
    }

    public double XCell {
        get => model.XCell;
        set {
            ValidateCoordinate(value, document.ColumnCount);
            model.XCell = value;
            changed();
        }
    }

    public double YCell {
        get => model.YCell;
        set {
            ValidateCoordinate(value, document.RowCount);
            model.YCell = value;
            changed();
        }
    }

    public double YawDegrees {
        get => model.YawDegrees;
        set {
            if (!double.IsFinite(value)) {
                throw new ArgumentException("Enter a finite rotation in degrees.");
            }
            model.YawDegrees = value;
            changed();
        }
    }

    public double ScaleCells {
        get => model.ScaleCells;
        set {
            if (!(value > 0 && value + model.ElevationCells <= float.MaxValue / document.CellHeight)) {
                throw new ArgumentException("Enter a positive model height in cells.");
            }
            model.ScaleCells = value;
            changed();
        }
    }

    public double ElevationCells {
        get => model.ElevationCells;
        set {
            if (!(value >= 0 && value + model.ScaleCells <= float.MaxValue / document.CellHeight)) {
                throw new ArgumentException("Enter a nonnegative elevation above the floor in cells.");
            }
            model.ElevationCells = value;
            changed();
        }
    }

    public bool Collision {
        get => model.Collision;
        set {
            model.Collision = value;
            changed();
        }
    }

    public bool Backdrop {
        get => model.Backdrop;
        set {
            model.Backdrop = value;
            changed();
        }
    }

    public double SwingDegrees {
        get => model.SwingDegrees;
        set {
            model.SwingDegrees = double.IsFinite(value) ? Math.Clamp(value, -180, 180) : 0;
            changed();
        }
    }

    public bool LightEnabled {
        get => model.Light?.Enabled == true;
        set {
            if (LightEnabled != value) {
                SetLight(Light with { Enabled = value });
                PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(LightEnabled)));
            }
        }
    }

    public string LightColor {
        get => Light.Color;
        set => SetLight(Light with { Color = value.Trim().ToUpperInvariant() });
    }

    public double LightRangeCells {
        get => Light.RangeCells;
        set => SetLight(Light with { RangeCells = value });
    }

    public double LightIntensity {
        get => Light.Intensity;
        set => SetLight(Light with { Intensity = value });
    }

    public double LightHeightFraction {
        get => Light.HeightFraction;
        set => SetLight(Light with { HeightFraction = value });
    }

    public string BaseColorTexture
    {
        get => ModelAsset.Texture;
        set => SetAsset(ModelAsset with {
            Texture = MappedTextureKey(document, value) ?? throw new ArgumentException("Choose a base color texture.")
        });
    }

    public double Metallic
    {
        get => Material.Metallic;
        set => SetMaterial(Material with { Metallic = MaterialFactor(value) });
    }

    public double Roughness
    {
        get => Material.Roughness;
        set => SetMaterial(Material with { Roughness = MaterialFactor(value) });
    }

    public double PanoramaReflection
    {
        get => Material.PanoramaReflection;
        set => SetMaterial(Material with { PanoramaReflection = MaterialFactor(value) });
    }

    public string NormalTexture
    {
        get => Material.NormalTexture ?? string.Empty;
        set => SetMaterial(Material with { NormalTexture = MappedTextureKey(document, value) });
    }

    public string MetallicRoughnessTexture
    {
        get => Material.MetallicRoughnessTexture ?? string.Empty;
        set => SetMaterial(Material with { MetallicRoughnessTexture = MappedTextureKey(document, value) });
    }

    public string EmissiveTexture
    {
        get => Material.EmissiveTexture ?? string.Empty;
        set => SetMaterial(Material with { EmissiveTexture = MappedTextureKey(document, value) });
    }

    public string WalkwayJson
    {
        get => ModelAsset.Walkway is { } walkway ? JsonSerializer.Serialize(walkway, WalkwayJsonOptions) : string.Empty;
        set
        {
            WorldModelWalkway? walkway = null;
            if (!string.IsNullOrWhiteSpace(value)) {
                walkway = JsonSerializer.Deserialize<WorldModelWalkway>(value, WalkwayJsonOptions);
                if (walkway is null || !WorldJsonDocumentService.IsValidWalkway(walkway)) {
                    throw new ArgumentException("Use six coordinates per floor segment and four per barrier.");
                }
            }
            SetAsset(ModelAsset with { Walkway = walkway });
        }
    }

    private static double MaterialFactor(double value) => value is >= 0 and <= 1
        ? value : throw new ArgumentException("Enter a value between 0 and 1.");

    internal static string? MappedTextureKey(EditorMapDocument document, string value)
    {
        if (string.IsNullOrWhiteSpace(value)) {
            return null;
        }
        var text = value.Trim();
        if (text.Length != 2 || !byte.TryParse(text, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var key)
            || key is 0 or 0xff || !document.TextureMap.ContainsKey(key)) {
            throw new ArgumentException("Enter a two-digit texture key from the texture palette.");
        }
        return $"{key:x2}";
    }

    private void SetMaterial(WorldModelMaterial material) => SetAsset(ModelAsset with { Material = material });

    private void SetAsset(WorldModelAsset asset)
    {
        if (ModelAsset != asset) {
            document.ModelAssets[model.Asset] = asset;
            changed();
        }
    }

    private void SetLight(WorldModelLight light)
    {
        if (!light.IsValid(document.CellHeight)) {
            throw new ArgumentException("Use #RRGGBB, a positive range, nonnegative intensity and height between 0 and 1.");
        }
        model.Light = light;
        changed();
    }

    private static void ValidateCoordinate(double value, int bound)
    {
        if (!(value >= 0 && value < bound)) {
            throw new ArgumentException("The center must be inside the map.");
        }
    }
}
