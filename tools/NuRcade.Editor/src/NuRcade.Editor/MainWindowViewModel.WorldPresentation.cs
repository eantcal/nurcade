using System.Text.Json;
using NuRcade.Editor.Core;

namespace NuRcade.Editor;

public sealed partial class MainWindowViewModel
{
    public bool WorldPanorama360
    {
        get => Document?.Panorama360 == true;
        set
        {
            if (Document is not { } document || document.Panorama360 == value) {
                return;
            }

            document.Panorama360 = value;
            if (!value) {
                document.SolarSkyMask = null;
            }
            OnPropertyChanged();
            OnPropertyChanged(nameof(WorldSolarSkyMask));
        }
    }

    public string WorldSolarSkyMask
    {
        get => Document?.SolarSkyMask ?? string.Empty;
        set
        {
            if (Document is not { } document) {
                return;
            }

            var texture = ModelInstanceViewModel.MappedTextureKey(document, value);
            if (texture is not null && (!document.Panorama360
                || (string.IsNullOrWhiteSpace(document.DefaultHorizonImage ?? document.RootHorizonImage)
                    && !document.TextureMap.ContainsKey(0xff)))) {
                throw new ArgumentException("Choose a background image and enable the 360° panorama first.");
            }
            document.SolarSkyMask = texture;
            OnPropertyChanged();
        }
    }

    public string? WorldStartLayerId
    {
        get => Document?.StartLayerId ?? Document?.ActiveLayerId;
        set
        {
            if (Document is not { } document || value == WorldStartLayerId
                || !document.Layers.Any(layer => layer.Id == value)) {
                return;
            }

            document.StartLayerId = value;
            RemoveUnavailableOpeningModels();
            NotifyWorldPresentationChanged();
        }
    }

    private IReadOnlyList<WorldModelInstance> OpeningModels => Document is not { } document
        ? []
        : document.Layers.Count == 0 ? document.Models
        : document.Layers.FirstOrDefault(layer => layer.Id == WorldStartLayerId)?.Models ?? [];

    public IReadOnlyList<string> OpeningModelChoices =>
        [string.Empty, .. OpeningModels.Select(model => model.Asset).Distinct(StringComparer.Ordinal).Order(StringComparer.Ordinal)];

    public IReadOnlyList<string> OpeningRampChoices =>
        [string.Empty, .. OpeningModelChoices.Where(name => name.Length > 0 && name != WorldOpeningModel)];

    public string WorldOpeningModel
    {
        get => Document?.LandingIntroModel ?? string.Empty;
        set
        {
            if (Document is not { } document || value is null || value == WorldOpeningModel) {
                return;
            }
            if (!OpeningModelChoices.Contains(value)) {
                throw new ArgumentException("Place the model on the starting level first.");
            }

            document.LandingIntroModel = value.Length == 0 ? null : value;
            RemoveUnavailableOpeningModels();
            NotifyWorldPresentationChanged();
        }
    }

    public string WorldOpeningRamp
    {
        get => Document?.LandingIntroRamp?.Asset ?? string.Empty;
        set
        {
            if (Document is not { } document || value is null || value == WorldOpeningRamp) {
                return;
            }
            if (!OpeningRampChoices.Contains(value) || (value.Length > 0 && WorldOpeningModel.Length == 0)) {
                throw new ArgumentException("Choose a different model placed on the starting level.");
            }

            document.LandingIntroRamp = value.Length == 0 ? null
                : document.LandingIntroRamp is { } ramp ? ramp with { Asset = value }
                : new WorldLandingRamp {
                    Asset = value,
                    Hinge = new WorldLandingHinge { HeightFraction = 0.25, ClosedDegrees = 120 }
                };
            OnPropertyChanged();
            OnPropertyChanged(nameof(WorldOpeningRampJson));
        }
    }

    public string WorldOpeningRampJson
    {
        get => Document?.LandingIntroRamp is { } ramp ? JsonSerializer.Serialize(ramp, SpriteWriteOptions) : string.Empty;
        set
        {
            if (Document is not { } document || document.LandingIntroRamp is null) {
                return;
            }

            var ramp = JsonSerializer.Deserialize<WorldLandingRamp>(value, SpriteReadOptions);
            if (ramp is null || ramp.Asset != WorldOpeningRamp) {
                throw new ArgumentException("Keep the selected ramp asset and edit its camera and hinge.");
            }
            if (ramp.Hinge is { } hinge && (!(hinge.HeightFraction is >= 0 and <= 1)
                || !double.IsFinite(hinge.ForwardFraction) || !(hinge.ClosedDegrees is > 0 and <= 180))) {
                throw new ArgumentException("Use hinge height 0–1, a finite forward offset, and a closing angle above 0° and up to 180°.");
            }
            var grid = document.Layers.FirstOrDefault(layer => layer.Id == WorldStartLayerId)?.Grid;
            if (ramp.Camera is { } camera
                && (!(camera.XCell >= 0 && camera.XCell < (grid?.Columns ?? document.ColumnCount))
                    || !(camera.YCell >= 0 && camera.YCell < (grid?.Rows ?? document.RowCount))
                    || !double.IsFinite(camera.FacingDegrees))) {
                throw new ArgumentException("Place the opening camera inside the starting level.");
            }
            document.LandingIntroRamp = ramp;
            OnPropertyChanged();
        }
    }

    public IReadOnlyList<string> ModelAssetNames => Document is { } document
        ? document.ModelAssets.Keys.Order(StringComparer.Ordinal).ToList()
        : [];

    public RelayCommand PlaceModelCommand { get; }

    private void RemoveUnavailableOpeningModels()
    {
        if (Document is not { } document) {
            return;
        }

        if (!OpeningModelChoices.Contains(WorldOpeningModel)) {
            document.LandingIntroModel = null;
        }
        if (document.LandingIntroModel is null || !OpeningRampChoices.Contains(WorldOpeningRamp)) {
            document.LandingIntroRamp = null;
        }
    }

    private void NotifyWorldPresentationChanged()
    {
        OnPropertyChanged(nameof(WorldPanorama360));
        OnPropertyChanged(nameof(WorldSolarSkyMask));
        OnPropertyChanged(nameof(WorldStartLayerId));
        OnPropertyChanged(nameof(OpeningModelChoices));
        OnPropertyChanged(nameof(OpeningRampChoices));
        OnPropertyChanged(nameof(WorldOpeningModel));
        OnPropertyChanged(nameof(WorldOpeningRamp));
        OnPropertyChanged(nameof(WorldOpeningRampJson));
    }
}
