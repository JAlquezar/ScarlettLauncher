using System.ComponentModel;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>What one line of the ranking shows. It is updated in place, so the list keeps its scroll and its choice.</summary>
public sealed class PortRowView(PortRow row) : INotifyPropertyChanged
{
    private const double FullBar = 72;
    private static readonly Brush Quiet = Frozen(0x5C, 0x66, 0x75), Plain = Frozen(0x8F, 0x99, 0xAB), Bright = Frozen(0xED, 0xF0, 0xF5),
        Good = Frozen(0x3F, 0xBF, 0x7F), Notice = Frozen(0xF0, 0xB4, 0x29);

    public event PropertyChangedEventHandler? PropertyChanged;

    public PortRow Row { get; private set; } = row;
    public string Id => Row.Port.Id;
    public string Name => Row.Port.Name;
    public bool IsActive { get; private set; }
    public bool JustChanged { get; private set; }
    public ImageSource? Icon { get; private set; }
    public string StateText { get; private set; } = "";
    public Brush StateBrush { get; private set; } = Plain;

    public string PlaceText => Row.Place?.ToString() ?? "";
    public Brush PlaceBrush => Row.Place <= 3 ? Bright : Quiet;
    public string ScoreText => Row.Score is { } score ? score.ToString("0.0") : "–";
    public double ScoreWidth => Math.Clamp((Row.Score ?? 0) / 100, 0, 1) * FullBar;
    public Brush ScoreBrush => Row.Score >= 90 ? Good : Row.Score >= 50 ? Notice : Quiet;
    public string FpsText => Row.Numbers.Fps is { } fps ? fps.ToString("0") : "–";
    public string VramText => Row.Numbers.VramGb is { } vram ? I18n.F("str.ports.gb_fmt", vram.ToString("0.#")) : "–";
    public string Spoken => $"{PlaceText} {Name}, {ScoreText}, {StateText}";

    public void Update(PortRow next, bool active, string state, bool installed, bool hasUpdate, bool animate)
    {
        JustChanged = animate && (next.Place != Row.Place || next.Score != Row.Score || next.Numbers.Fps != Row.Numbers.Fps);
        Row = next;
        IsActive = active;
        StateText = state;
        StateBrush = hasUpdate ? Notice : installed ? Good : Plain;
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));
    }

    public void SetIcon(ImageSource? icon)
    {
        Icon = icon;
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Icon)));
    }

    private static Brush Frozen(byte r, byte g, byte b)
    {
        var brush = new SolidColorBrush(Color.FromRgb(r, g, b));
        brush.Freeze();
        return brush;
    }
}
