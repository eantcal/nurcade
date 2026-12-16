using System.Windows.Media;
using System.Windows.Media.Media3D;
using NuRcade.Editor.Core;

namespace NuRcade.Editor;

public sealed partial class MainWindowViewModel
{
    private IReadOnlyDictionary<WorldModelInstance, WorldPreviewModelVisual> m_previewModels =
        new Dictionary<WorldModelInstance, WorldPreviewModelVisual>();
    private ModelInstanceViewModel? m_selectedModel;
    private PreviewModelDrag? m_modelDragPreview;
    private bool m_isOrbitingPreview;
    private bool m_previewFrameWhileOrbiting;
    private GeometryModel3D? m_orbitFrame;
    private GeometryModel3D? m_modelOutline;

    public ModelInstanceViewModel? SelectedModel
    {
        get => m_selectedModel;
        set
        {
            if (ReferenceEquals(m_selectedModel, value)) {
                return;
            }
            m_selectedModel = value;
            OnPropertyChanged();
            RefreshModelOutline();
        }
    }

    public IReadOnlyList<ModelMouseTool> ModelMouseTools { get; } = Enum.GetValues<ModelMouseTool>();
    public ModelMouseTool SelectedModelMouseTool { get; set; }

    public bool PreviewFrameWhileOrbiting
    {
        get => m_previewFrameWhileOrbiting;
        set
        {
            if (m_previewFrameWhileOrbiting != value) {
                m_previewFrameWhileOrbiting = value;
                OnPropertyChanged();
                UpdateOrbitFrame();
            }
        }
    }

    public bool IsPreviewFrameVisible => m_orbitFrame is not null;
    public Model3D DisplayedPreview3DModel => (Model3D?)m_orbitFrame ?? Preview3DModel;
    public Model3D? DisplayedModelOutline => IsPreviewFrameVisible ? null : m_modelOutline;

    internal void BeginPreviewOrbit()
    {
        m_isOrbitingPreview = true;
        UpdateOrbitFrame();
    }

    internal void EndPreviewOrbit()
    {
        if (!m_isOrbitingPreview) {
            return;
        }
        m_isOrbitingPreview = false;
        m_orbitFrame = null;
        OnPropertyChanged(nameof(IsPreviewFrameVisible));
        RefreshPreview3D();
    }

    private void UpdateOrbitFrame()
    {
        m_orbitFrame = m_isOrbitingPreview && PreviewFrameWhileOrbiting && Document is { } document
            ? Preview3DFrame.Create(Color.FromRgb(92, 192, 214), document.ColumnCount, 1, document.RowCount, 0.035)
            : null;
        OnPropertyChanged(nameof(IsPreviewFrameVisible));
        OnPropertyChanged(nameof(DisplayedPreview3DModel));
        OnPropertyChanged(nameof(DisplayedModelOutline));
    }

    internal void SelectPreviewModel(WorldModelInstance model) =>
        SelectedModel = Models.FirstOrDefault(view => ReferenceEquals(view.Instance, model));

    internal void PreviewModelTransform(PreviewModelDrag drag)
    {
        m_modelDragPreview = drag;
        RefreshPreviewModelTransform();
    }

    internal void FinishModelTransform(PreviewModelDrag drag, bool commit)
    {
        m_modelDragPreview = null;
        if (Document is not { } document || !document.ActiveModels.Any(model => ReferenceEquals(model, drag.Model))) {
            return;
        }

        var before = ModelPose.Read(drag.Model);
        if (commit && before != drag.Current) {
            ApplyModelPose(drag.Model, drag.Current);
            RecordUndoAction(new ModelPoseUndo(this, drag.Model, before, drag.Current));
        }
        else if (m_previewModels.TryGetValue(drag.Model, out var visual)) {
            WorldPreview3DBuilder.UpdateModelTransform(document, drag.Model, visual);
            RefreshModelOutline();
        }
    }

    private void ApplyModelPose(WorldModelInstance model, ModelPose pose)
    {
        pose.Apply(model);
        if (Document is { } document && m_previewModels.TryGetValue(model, out var visual)) {
            WorldPreview3DBuilder.UpdateModelTransform(document, model, visual);
            RefreshModelOutline();
        }
        Models.FirstOrDefault(view => ReferenceEquals(view.Instance, model))?.NotifyTransformChanged();
    }

    private void RefreshPreviewModelTransform()
    {
        if (Document is { } document && m_modelDragPreview is { } drag
            && m_previewModels.TryGetValue(drag.Model, out var visual)) {
            var preview = drag.Model with { };
            drag.Current.Apply(preview);
            WorldPreview3DBuilder.UpdateModelTransform(document, preview, visual);
        }
        RefreshModelOutline();
    }

    private void RefreshModelOutline()
    {
        if (SelectedModel is { } selected && m_previewModels.TryGetValue(selected.Instance, out var visual)
            && visual.Geometry.Bounds is { IsEmpty: false } bounds) {
            var outline = m_modelOutline ??= Preview3DFrame.Create(Color.FromRgb(255, 207, 97), 1, 1, 1, 0.015);
            var matrix = Matrix3D.Identity;
            matrix.Scale(new Vector3D(Math.Max(0.06, bounds.SizeX), Math.Max(0.06, bounds.SizeY), Math.Max(0.06, bounds.SizeZ)));
            matrix.Translate(new Vector3D(bounds.X, bounds.Y, bounds.Z));
            outline.Transform = new MatrixTransform3D(matrix);
        }
        else {
            m_modelOutline = null;
        }
        OnPropertyChanged(nameof(DisplayedModelOutline));
    }

    private sealed class ModelPoseUndo(MainWindowViewModel owner, WorldModelInstance model, ModelPose before, ModelPose after)
        : IEditorUndoAction
    {
        public void Undo() => owner.ApplyModelPose(model, before);
        public void Redo() => owner.ApplyModelPose(model, after);
    }
}
