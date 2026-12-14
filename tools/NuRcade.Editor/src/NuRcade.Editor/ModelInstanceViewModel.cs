using System.ComponentModel;
using NuRcade.Editor.Core;

namespace NuRcade.Editor;

public sealed class ModelInstanceViewModel(WorldModelInstance model, EditorMapDocument document, Action changed)
    : INotifyPropertyChanged
{
    private static readonly WorldModelLight DefaultLight = new();
    private WorldModelLight Light => model.Light ?? DefaultLight;
    public event PropertyChangedEventHandler? PropertyChanged;
    public string Asset => model.Asset;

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
