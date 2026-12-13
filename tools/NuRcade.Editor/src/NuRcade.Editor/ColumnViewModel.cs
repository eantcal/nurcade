using System.Globalization;
using NuRcade.Editor.Core;

namespace NuRcade.Editor;

public sealed class ColumnViewModel(WorldColumn column, EditorMapDocument document, Action changed)
{
    public double XCell {
        get => column.XCell;
        set {
            ValidateCoordinate(value, document.ColumnCount);
            column.XCell = value;
            changed();
        }
    }

    public double YCell {
        get => column.YCell;
        set {
            ValidateCoordinate(value, document.RowCount);
            column.YCell = value;
            changed();
        }
    }

    public int Radius {
        get => column.Radius;
        set {
            ValidateSize(value);
            column.Radius = value;
            changed();
        }
    }

    public int Height {
        get => column.Height;
        set {
            ValidateSize(value);
            column.Height = value;
            changed();
        }
    }

    public string Texture {
        get => column.Texture;
        set {
            if (value?.Length != 2 || !byte.TryParse(value, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var key)
                || key is 0 or 0xff || !document.TextureMap.ContainsKey(key)) {
                throw new ArgumentException("Enter a mapped opaque texture ID.");
            }
            column.Texture = value;
            changed();
        }
    }

    public bool Collision {
        get => column.Collision;
        set {
            column.Collision = value;
            changed();
        }
    }

    private static void ValidateCoordinate(double value, int bound)
    {
        if (!(value >= 0 && value < bound)) {
            throw new ArgumentException("The center must be inside the map.");
        }
    }

    private static void ValidateSize(int value)
    {
        if (value <= 0) {
            throw new ArgumentException("Enter a positive size in world units.");
        }
    }
}
