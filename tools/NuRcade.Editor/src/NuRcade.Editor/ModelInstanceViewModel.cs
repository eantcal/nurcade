using NuRcade.Editor.Core;

namespace NuRcade.Editor;

public sealed class ModelInstanceViewModel(WorldModelInstance model, EditorMapDocument document, Action changed)
{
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
            if (!(value > 0 && value <= float.MaxValue / document.CellHeight)) {
                throw new ArgumentException("Enter a positive model height in cells.");
            }
            model.ScaleCells = value;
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

    private static void ValidateCoordinate(double value, int bound)
    {
        if (!(value >= 0 && value < bound)) {
            throw new ArgumentException("The center must be inside the map.");
        }
    }
}
