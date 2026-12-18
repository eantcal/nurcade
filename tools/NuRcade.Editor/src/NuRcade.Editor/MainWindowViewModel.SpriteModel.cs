using System.Text.Json;
using System.Windows;
using Microsoft.Win32;
using NuRcade.Editor.Core;

namespace NuRcade.Editor;

public sealed partial class MainWindowViewModel
{
    private JsonElement? SpriteModelEntry =>
        Document is { } document && document.SpriteModels.TryGetValue(m_loadedSpriteSetName, out var entry) ? entry : null;

    private SpriteModelDefinition? SpriteModel => SpriteModelEntry is { } entry ? SpriteModelDefinition.Read(entry) : null;

    public bool CanEditSpriteModel => Document is not null && !string.IsNullOrWhiteSpace(m_loadedSpriteSetName);
    public bool HasSpriteModel => SpriteModel is { Asset.Length: > 0 };
    public string SpriteModelTitle => CanEditSpriteModel ? $"3D model of {m_loadedSpriteSetName}" : "3D model";
    public IReadOnlyList<string> SpriteModelChoices => [string.Empty, .. ModelAssetNames];
    public RelayCommand ImportSpriteModelCommand { get; }

    public string SpriteModelHint => SpriteModelEntry switch {
        null => "Drawn as a 2D sprite. Choose an imported model to replace it in every place that uses this sprite set.",
        { } entry when SpriteModelDefinition.IsAnimated(entry) =>
            "This model has animations. Choosing another one removes them; undo restores them.",
        _ => "This model stands still in the game. Animations, sounds and fragments are authored in JSON."
    };

    public string? SpriteModelAsset
    {
        get => SpriteModel?.Asset ?? string.Empty;
        set
        {
            // The drop-down reports null while the model list is rebuilt; that is not an edit.
            if (value is null || !CanEditSpriteModel || value == SpriteModelAsset) {
                return;
            }
            if (value.Length == 0) {
                var users = SpriteModelDefinition.UsersOfDebris(Document!.SpriteModels, m_loadedSpriteSetName).ToList();
                if (users.Count > 0) {
                    throw new ArgumentException($"This model is what remains of {string.Join(", ", users)}.");
                }
                SetSpriteModel(null);
                return;
            }
            if (!Document!.ModelAssets.ContainsKey(value)) {
                throw new ArgumentException("Import the model first.");
            }
            UpdateSpriteModel((SpriteModel ?? new(value, 1, SpriteModelDefinition.ImportedYawDegrees)) with { Asset = value });
        }
    }

    public double SpriteModelScale
    {
        get => SpriteModel?.Scale ?? 1;
        set
        {
            if (!(value > 0 && value <= float.MaxValue / 4096)) {
                throw new ArgumentException("Enter a positive height relative to the sprite.");
            }
            if (SpriteModel is { } model) {
                UpdateSpriteModel(model with { Scale = value });
            }
        }
    }

    public double SpriteModelYawDegrees
    {
        get => SpriteModel?.YawDegrees ?? 0;
        set
        {
            if (!double.IsFinite(value)) {
                throw new ArgumentException("Enter a finite rotation in degrees.");
            }
            if (SpriteModel is { } model) {
                UpdateSpriteModel(model with { YawDegrees = value });
            }
        }
    }

    /// <summary>Imports a model for the current sprite set without placing it on the map by itself.</summary>
    public void ImportSpriteModelFrom(string path)
    {
        if (!CanEditSpriteModel) {
            throw new InvalidOperationException("Choose a sprite set for the model.");
        }
        SpriteModelAsset = ImportModelAsset(path);
    }

    private void ImportSpriteModelFromDialog()
    {
        var dialog = new OpenFileDialog {
            Title = "Import a glTF binary model",
            Filter = "glTF binary model (*.glb)|*.glb",
            CheckFileExists = true
        };
        if (dialog.ShowDialog() != true) {
            return;
        }
        try {
            ImportSpriteModelFrom(dialog.FileName);
        }
        catch (Exception error) {
            MessageBox.Show(error.Message, "Model import failed", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    private void UpdateSpriteModel(SpriteModelDefinition model)
    {
        if (model != SpriteModel) {
            SetSpriteModel(model.Apply(SpriteModelEntry));
        }
    }

    private void SetSpriteModel(JsonElement? entry)
    {
        var spriteSet = m_loadedSpriteSetName;
        var before = SpriteModelEntry;
        WriteSpriteModel(spriteSet, entry);
        RecordUndoAction(new SpriteModelUndo(this, spriteSet, before, entry));
    }

    private void WriteSpriteModel(string spriteSet, JsonElement? entry)
    {
        if (Document is not { } document) {
            return;
        }
        if (entry is { } value) {
            document.SpriteModels[spriteSet] = value;
        }
        else {
            document.SpriteModels.Remove(spriteSet);
        }
        NotifySpriteModelChanged();
        SchedulePreview3DRefresh();
    }

    private void NotifySpriteModelChanged()
    {
        ImportSpriteModelCommand.RaiseCanExecuteChanged();
        foreach (var property in new[] {
            nameof(CanEditSpriteModel), nameof(HasSpriteModel), nameof(SpriteModelTitle), nameof(SpriteModelChoices),
            nameof(SpriteModelAsset), nameof(SpriteModelScale), nameof(SpriteModelYawDegrees), nameof(SpriteModelHint)
        }) {
            OnPropertyChanged(property);
        }
    }

    private sealed class SpriteModelUndo(MainWindowViewModel owner, string spriteSet, JsonElement? before, JsonElement? after)
        : IEditorUndoAction
    {
        public void Undo() => owner.WriteSpriteModel(spriteSet, before);
        public void Redo() => owner.WriteSpriteModel(spriteSet, after);
    }
}
