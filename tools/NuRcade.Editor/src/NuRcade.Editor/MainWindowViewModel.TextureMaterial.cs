using NuRcade.Editor.Core;

namespace NuRcade.Editor;

public enum TextureMaterialKind { None, Procedural, Scanned }

public sealed partial class MainWindowViewModel
{
    private static readonly WorldWallMaterial DefaultWallMaterial = new(0.7, 1, 0);
    private static readonly WorldSurfaceMaterial EmptySurfaceMaterial = new(string.Empty, string.Empty);
    private TextureMaterialKind m_textureMaterialKind;
    // The scanned settings shown in the panel. They reach the world only once both maps are valid.
    private WorldSurfaceMaterial m_surfaceMaterialDraft = EmptySurfaceMaterial;

    private byte MaterialTextureKey => SelectedTexture?.Asset.Key ?? 0;

    public IReadOnlyList<TextureMaterialKind> TextureMaterialKinds { get; } = Enum.GetValues<TextureMaterialKind>();
    public IReadOnlyList<int> TextureRepeatChoices { get; } = [1, 2, 3, 4, 5, 6, 7, 8];
    public bool CanEditTextureMaterial => Document is not null && MaterialTextureKey is not (0 or 0xff);
    public bool IsProceduralTextureMaterial => m_textureMaterialKind == TextureMaterialKind.Procedural;
    public bool IsScannedTextureMaterial => m_textureMaterialKind == TextureMaterialKind.Scanned;
    public string TextureMaterialTitle => CanEditTextureMaterial
        ? $"Material of {TextureKey(MaterialTextureKey)} - {SelectedTexture!.Name}"
        : "Material";

    public string TextureMaterialHint => m_textureMaterialKind switch {
        TextureMaterialKind.Scanned when SurfaceMaterialProblem(m_surfaceMaterialDraft) is { } problem => problem,
        TextureMaterialKind.None => "Flat shading. Choose a material to add relief in the OpenGL renderer.",
        _ => "Visible in the game with the OpenGL renderer; the 3D Map View shows the plain image."
    };

    public TextureMaterialKind TextureMaterialKind
    {
        get => m_textureMaterialKind;
        set
        {
            if (!CanEditTextureMaterial || value == m_textureMaterialKind) {
                return;
            }

            m_textureMaterialKind = value;
            if (value == TextureMaterialKind.Scanned) {
                m_surfaceMaterialDraft = SuggestSurfaceMaterial();
                CommitSurfaceMaterial();
            }
            else {
                SetTextureMaterial(value == TextureMaterialKind.Procedural ? DefaultWallMaterial : null, null);
            }
        }
    }

    private WorldWallMaterial SelectedWallMaterial =>
        Document?.WallMaterials.GetValueOrDefault(MaterialTextureKey) ?? DefaultWallMaterial;

    public double TextureRoughness
    {
        get => SelectedWallMaterial.Roughness;
        set => SetWallMaterial(SelectedWallMaterial with { Roughness = InRange(value, 0.07, 1) });
    }

    public double TextureRelief
    {
        get => SelectedWallMaterial.Relief;
        set => SetWallMaterial(SelectedWallMaterial with { Relief = InRange(value, 0, 2) });
    }

    public int TexturePanels
    {
        get => SelectedWallMaterial.Panels;
        set => SetWallMaterial(SelectedWallMaterial with { Panels = (int)InRange(value, 0, 32) });
    }

    public string? TextureNormalMap
    {
        get => m_surfaceMaterialDraft.NormalTexture;
        set => SetSurfaceDraft(value is null ? null : m_surfaceMaterialDraft with { NormalTexture = value });
    }

    public string? TextureArmMap
    {
        get => m_surfaceMaterialDraft.ArmTexture;
        set => SetSurfaceDraft(value is null ? null : m_surfaceMaterialDraft with { ArmTexture = value });
    }

    public int TextureRepeat
    {
        get => m_surfaceMaterialDraft.Repeat;
        set => SetSurfaceDraft(value is < 1 or > 8 ? null : m_surfaceMaterialDraft with { Repeat = value });
    }

    private static double InRange(double value, double minimum, double maximum) =>
        value >= minimum && value <= maximum
            ? value
            : throw new ArgumentException(FormattableString.Invariant($"Enter a value between {minimum} and {maximum}."));

    private void SetWallMaterial(WorldWallMaterial material)
    {
        if (IsProceduralTextureMaterial) {
            SetTextureMaterial(material, null);
        }
    }

    // The drop-downs report null while the texture list is rebuilt; that is not an edit.
    private void SetSurfaceDraft(WorldSurfaceMaterial? draft)
    {
        if (draft is null || !IsScannedTextureMaterial || draft == m_surfaceMaterialDraft) {
            return;
        }

        m_surfaceMaterialDraft = draft;
        CommitSurfaceMaterial();
    }

    private void CommitSurfaceMaterial()
    {
        if (SurfaceMaterialProblem(m_surfaceMaterialDraft) is null) {
            SetTextureMaterial(null, m_surfaceMaterialDraft);
        }
        else {
            NotifyTextureMaterialChanged();
        }
    }

    private string? SurfaceMaterialProblem(WorldSurfaceMaterial material)
    {
        if (material.NormalTexture.Length == 0 || material.ArmTexture.Length == 0) {
            return "Not applied yet: choose both the normal map and the ARM map.";
        }

        var key = TextureKey(MaterialTextureKey);
        return material.NormalTexture == material.ArmTexture || material.NormalTexture == key || material.ArmTexture == key
            || material.NormalTexture == "ff" || material.ArmTexture == "ff"
            ? "Not applied yet: the image, the normal map and the ARM map must be three different textures."
            : null;
    }

    /// <summary>Finds the maps that share the base name of a downloaded scan, such as brick_diff, brick_nor_gl and brick_arm.</summary>
    private WorldSurfaceMaterial SuggestSurfaceMaterial()
    {
        var document = Document!;
        var file = document.TextureMap[MaterialTextureKey];
        var marker = file.LastIndexOf("_diff", StringComparison.OrdinalIgnoreCase);
        if (marker < 0) {
            return EmptySurfaceMaterial;
        }

        string Find(string suffix) => document.TextureMap
            .Where(texture => texture.Key is not (0 or 0xff)
                && texture.Value.StartsWith(file[..marker] + suffix, StringComparison.OrdinalIgnoreCase))
            .OrderBy(texture => texture.Key)
            .Select(texture => TextureKey(texture.Key))
            .FirstOrDefault(string.Empty);
        return new WorldSurfaceMaterial(Find("_nor_gl"), Find("_arm"));
    }

    private void SetTextureMaterial(WorldWallMaterial? wall, WorldSurfaceMaterial? surface)
    {
        var key = MaterialTextureKey;
        var before = ReadTextureMaterial(key);
        var after = new TextureMaterial(wall, surface);
        if (before != after) {
            WriteTextureMaterial(key, after);
            RecordUndoAction(new TextureMaterialUndo(this, key, before, after));
        }
        NotifyTextureMaterialChanged();
    }

    private TextureMaterial ReadTextureMaterial(byte key) =>
        new(Document?.WallMaterials.GetValueOrDefault(key), Document?.SurfaceMaterials.GetValueOrDefault(key));

    private void WriteTextureMaterial(byte key, TextureMaterial material)
    {
        if (Document is not { } document) {
            return;
        }

        document.WallMaterials.Remove(key);
        document.SurfaceMaterials.Remove(key);
        if (material.Wall is { } wall) {
            document.WallMaterials[key] = wall;
        }
        if (material.Surface is { } surface) {
            document.SurfaceMaterials[key] = surface;
        }
    }

    private void RestoreTextureMaterial(byte key, TextureMaterial material)
    {
        WriteTextureMaterial(key, material);
        var texture = Textures.FirstOrDefault(item => item.Asset.Key == key);
        if (texture is not null && texture != SelectedTexture) {
            SelectedTexture = texture;
        }
        else {
            LoadTextureMaterial();
        }
    }

    private void LoadTextureMaterial()
    {
        var material = ReadTextureMaterial(MaterialTextureKey);
        m_surfaceMaterialDraft = material.Surface is { } surface
            ? surface with { NormalTexture = surface.NormalTexture.ToLowerInvariant(), ArmTexture = surface.ArmTexture.ToLowerInvariant() }
            : EmptySurfaceMaterial;
        m_textureMaterialKind = material.Surface is not null ? TextureMaterialKind.Scanned
            : material.Wall is not null ? TextureMaterialKind.Procedural
            : TextureMaterialKind.None;
        NotifyTextureMaterialChanged();
    }

    private void NotifyTextureMaterialChanged()
    {
        foreach (var property in new[] {
            nameof(CanEditTextureMaterial), nameof(TextureMaterialTitle), nameof(TextureMaterialKind),
            nameof(IsProceduralTextureMaterial), nameof(IsScannedTextureMaterial), nameof(TextureMaterialHint),
            nameof(TextureRoughness), nameof(TextureRelief), nameof(TexturePanels),
            nameof(TextureNormalMap), nameof(TextureArmMap), nameof(TextureRepeat)
        }) {
            OnPropertyChanged(property);
        }
    }

    private sealed record TextureMaterial(WorldWallMaterial? Wall, WorldSurfaceMaterial? Surface);

    private sealed class TextureMaterialUndo(MainWindowViewModel owner, byte key, TextureMaterial before, TextureMaterial after)
        : IEditorUndoAction
    {
        public void Undo() => owner.RestoreTextureMaterial(key, before);
        public void Redo() => owner.RestoreTextureMaterial(key, after);
    }
}
