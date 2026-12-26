using System.Globalization;
using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;

namespace ScarlettLauncher.Services.Joining;

/// <summary>
/// Draws an Adaptive Card with the look of the launcher. The card comes from the server that the player is joining: it can show
/// things and ask for answers, and nothing else. What it does not understand is left out.
/// </summary>
public sealed partial class CardView
{
    private const int MaxDepth = 24, MaxElements = 2000;

    private readonly Func<string, Brush> _brush;
    private readonly Func<string, Style?> _style;
    private readonly Dictionary<string, List<UIElement>> _named = new(StringComparer.Ordinal);
    private int _drawn;

    public CardView(Func<string, Brush> brush, Func<string, Style?> style) => (_brush, _style) = (brush, style);

    /// <summary>The player pressed a button that answers, and all the fields are right.</summary>
    public event Action<JsonObject>? Submitted;
    /// <summary>The player asked for a page. Nothing opens by itself.</summary>
    public event Action<string>? LinkAsked;

    /// <summary>Never throws because of the card: one that cannot be read shows the text that it brings, or none.</summary>
    public FrameworkElement Draw(string json)
    {
        var root = new StackPanel();
        try
        {
            if (JsonNode.Parse(json, documentOptions: new JsonDocumentOptions { MaxDepth = 64, AllowTrailingCommas = true }) is JsonObject card) Fill(root, card, 0);
        }
        catch (JsonException) { /* an empty card, with the button to leave */ }
        return root;
    }

    private void Fill(Panel into, JsonObject card, int depth)
    {
        foreach (JsonObject e in Objects(card["body"])) Add(into, e, depth + 1);
        if (Actions(card["actions"], depth + 1) is { } row) into.Children.Add(row);
    }

    private void Add(Panel into, JsonObject e, int depth)
    {
        if (depth > MaxDepth || ++_drawn > MaxElements) return;
        FrameworkElement? made = Make(e, depth);
        if (made is null)
        {
            if (e["fallback"] is JsonObject other) Add(into, other, depth + 1);
            return;
        }
        double gap = Gap(Str(e, "spacing"));
        bool first = into.Children.Count == 0;
        if (Flag(e, "separator") && !first)
        {
            var line = new Rectangle { Height = 1, Fill = _brush("Stroke"), Margin = new Thickness(0, gap / 2, 0, 0) };
            into.Children.Add(line);
            gap /= 2;
        }
        made.Margin = new Thickness(made.Margin.Left, made.Margin.Top + (first ? 0 : gap), made.Margin.Right, made.Margin.Bottom);
        Name(e, made);
        into.Children.Add(made);
    }

    private void Name(JsonObject e, UIElement made)
    {
        if (e["isVisible"] is JsonValue v && v.TryGetValue(out bool shown) && !shown) made.Visibility = Visibility.Collapsed;
        if (Str(e, "id") is not { Length: > 0 } id) return;
        if (!_named.TryGetValue(id, out var all)) _named[id] = all = [];
        all.Add(made);
    }

    private FrameworkElement? Make(JsonObject e, int depth) => Str(e, "type") switch
    {
        "TextBlock" => Words(e, Str(e, "text") ?? ""),
        "RichTextBlock" => Rich(e),
        "Image" => Picture(e, Str(e, "size"), depth),
        "ImageSet" => Pictures(e, depth),
        "Container" => Box(e, Stack(e["items"], depth), depth),
        "ColumnSet" => Box(e, Columns(e, depth), depth),
        "FactSet" => Facts(e),
        "Table" => Table(e, depth),
        "ActionSet" => Actions(e["actions"], depth),
        { } input when input.StartsWith("Input.", StringComparison.Ordinal) => Input(input, e),
        _ => null,
    };

    // ---------------------------------------------------------------- text and pictures

    private TextBlock Words(JsonObject e, string text)
    {
        TextBlock t = Look(new TextBlock { TextWrapping = Flag(e, "wrap") ? TextWrapping.Wrap : TextWrapping.NoWrap, TextTrimming = TextTrimming.CharacterEllipsis }, e);
        if (Str(e, "style") == "heading" && e["size"] is null) { t.FontSize = 18; t.FontWeight = FontWeights.SemiBold; }
        if (Num(e, "maxLines") is > 0 and < 200 and var lines) t.MaxHeight = Math.Ceiling(t.FontSize * 1.35) * lines;
        t.Inlines.AddRange(CardText.Read(text, _brush("Scarlet"), url => LinkAsked?.Invoke(url)));
        return t;
    }

    private TextBlock Look(TextBlock t, JsonObject e)
    {
        t.FontSize = Size(Str(e, "size"));
        t.FontWeight = Weight(Str(e, "weight"));
        t.Foreground = Color(Str(e, "color"), Flag(e, "isSubtle"));
        if (Str(e, "fontType")?.ToLowerInvariant() == "monospace") t.FontFamily = new FontFamily("Consolas");
        t.TextAlignment = Str(e, "horizontalAlignment")?.ToLowerInvariant() switch { "center" => TextAlignment.Center, "right" => TextAlignment.Right, _ => TextAlignment.Left };
        return t;
    }

    private static double Size(string? s) => s?.ToLowerInvariant() switch { "small" => 11.5, "medium" => 15, "large" => 18, "extralarge" => 24, _ => 13 };
    private static FontWeight Weight(string? w) => w?.ToLowerInvariant() switch { "bolder" => FontWeights.SemiBold, "lighter" => FontWeights.Light, _ => FontWeights.Normal };
    private Brush Color(string? c, bool subtle) => c?.ToLowerInvariant() switch
    {
        "accent" => _brush("Scarlet"), "good" => _brush("Ok"), "warning" => _brush("Warn"), "attention" => _brush("Err"), "dark" => _brush("Muted"),
        _ => _brush(subtle ? "Muted" : "Text"),
    };

    private TextBlock Rich(JsonObject e)
    {
        var t = new TextBlock { TextWrapping = TextWrapping.Wrap, FontSize = 13, Foreground = _brush("Text") };
        t.TextAlignment = Str(e, "horizontalAlignment")?.ToLowerInvariant() switch { "center" => TextAlignment.Center, "right" => TextAlignment.Right, _ => TextAlignment.Left };
        foreach (JsonNode? one in e["inlines"] as JsonArray ?? [])
        {
            if (one is JsonValue v && v.TryGetValue(out string? plain)) { t.Inlines.Add(new Run(plain)); continue; }
            if (one is not JsonObject run || Str(run, "text") is not { } text) continue;
            var r = new Run(text) { FontSize = Size(Str(run, "size")), FontWeight = Weight(Str(run, "weight")), Foreground = Color(Str(run, "color"), Flag(run, "isSubtle")) };
            if (Flag(run, "italic")) r.FontStyle = FontStyles.Italic;
            if (Flag(run, "underline")) r.TextDecorations = TextDecorations.Underline;
            if (Flag(run, "strikethrough")) r.TextDecorations = TextDecorations.Strikethrough;
            if (Flag(run, "highlight")) r.Background = _brush("ScarletTint");
            if (run["selectAction"] is JsonObject act)
            {
                var link = new Hyperlink(r) { Foreground = r.Foreground };
                link.Click += (_, _) => Run(act, null);
                t.Inlines.Add(link);
            }
            else t.Inlines.Add(r);
        }
        return t;
    }

    private FrameworkElement? Picture(JsonObject e, string? size, int depth)
    {
        if (Load(Str(e, "url")) is not { } source) return null;
        var image = new Image { Source = source, Stretch = Stretch.Uniform, HorizontalAlignment = Side(Str(e, "horizontalAlignment")), ToolTip = Str(e, "altText") };
        double? wide = size?.ToLowerInvariant() switch { "small" => 40, "medium" => 80, "large" => 160, _ => null };
        if (Pixels(Str(e, "width")) is { } w) { image.Width = w; image.Stretch = Pixels(Str(e, "height")) is null ? Stretch.Uniform : Stretch.Fill; }
        else if (wide is not null) image.Width = wide.Value;
        else if (size?.ToLowerInvariant() != "stretch") image.StretchDirection = StretchDirection.DownOnly;
        if (Pixels(Str(e, "height")) is { } h) image.Height = h;
        if (Str(e, "style")?.ToLowerInvariant() == "person")
            image.SizeChanged += (_, _) => image.Clip = new EllipseGeometry(new Rect(0, 0, image.ActualWidth, image.ActualHeight));
        return e["selectAction"] is JsonObject act ? Clickable(new Border { Child = image, HorizontalAlignment = image.HorizontalAlignment }, act) : image;
    }

    /// <summary>Only from the web or from the card itself, never from the disk of the player.</summary>
    public static BitmapImage? Load(string? url)
    {
        if (url is null) return null;
        try
        {
            var image = new BitmapImage();
            image.BeginInit();
            image.CacheOption = BitmapCacheOption.OnLoad;
            if (url.StartsWith("data:image/", StringComparison.OrdinalIgnoreCase) && url.IndexOf(";base64,", StringComparison.OrdinalIgnoreCase) is > 0 and var at)
                image.StreamSource = new MemoryStream(Convert.FromBase64String(url[(at + 8)..]));
            else if (Uri.TryCreate(url, UriKind.Absolute, out Uri? u) && u.Scheme == Uri.UriSchemeHttps) image.UriSource = u;
            else return null;
            image.DecodePixelWidth = 640;  // the window is not wider, and a huge picture does not fill the memory
            image.EndInit();
            return image;
        }
        catch (Exception ex) when (ex is FormatException or NotSupportedException or IOException or InvalidOperationException or ArgumentException) { return null; }
    }

    private WrapPanel Pictures(JsonObject e, int depth)
    {
        var all = new WrapPanel();
        foreach (JsonObject one in Objects(e["images"]))
            if (++_drawn <= MaxElements && Picture(one, Str(one, "size") ?? Str(e, "imageSize") ?? "medium", depth) is { } made)
            {
                made.Margin = new Thickness(0, 0, 8, 8);
                Name(one, made);
                all.Children.Add(made);
            }
        return all;
    }

    // ---------------------------------------------------------------- boxes

    private StackPanel Stack(JsonNode? items, int depth)
    {
        var panel = new StackPanel();
        foreach (JsonObject one in Objects(items)) Add(panel, one, depth + 1);
        return panel;
    }

    private FrameworkElement Box(JsonObject e, FrameworkElement content, int depth)
    {
        string? tint = Str(e, "style")?.ToLowerInvariant() switch { "emphasis" => "Panel2", "accent" => "ScarletTint", "good" or "attention" or "warning" => "Panel2", _ => null };
        double tall = Pixels(Str(e, "minHeight")) ?? 0;
        if (tint is null && tall == 0 && e["selectAction"] is null) return content;
        var box = new Border { Child = content, MinHeight = tall };
        if (tint is not null)
        {
            box.Background = _brush(tint);
            box.CornerRadius = new CornerRadius(8);
            box.Padding = new Thickness(12);
            if (Str(e, "style")?.ToLowerInvariant() is "good" or "attention" or "warning")
                (box.BorderBrush, box.BorderThickness) = (Color(Str(e, "style"), false), new Thickness(3, 0, 0, 0));
        }
        return e["selectAction"] is JsonObject act ? Clickable(box, act) : box;
    }

    private Grid Columns(JsonObject e, int depth)
    {
        var grid = new Grid();
        foreach (JsonObject c in Objects(e["columns"]))
        {
            FrameworkElement made = Box(c, Stack(c["items"], depth), depth);
            made.VerticalAlignment = Str(c, "verticalContentAlignment")?.ToLowerInvariant() switch { "center" => VerticalAlignment.Center, "bottom" => VerticalAlignment.Bottom, _ => VerticalAlignment.Top };
            Name(c, made);
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = Wide(c["width"], GridLength.Auto) });
            made.Margin = new Thickness(grid.ColumnDefinitions.Count == 1 ? 0 : Gap(Str(c, "spacing")), 0, 0, 0);
            Grid.SetColumn(made, grid.ColumnDefinitions.Count - 1);
            grid.Children.Add(made);
        }
        return grid;
    }

    private static GridLength Wide(JsonNode? width, GridLength otherwise)
    {
        if (width is not JsonValue v) return otherwise;
        if (v.TryGetValue(out double part)) return new GridLength(Math.Clamp(part, 0, 1000), GridUnitType.Star);
        if (!v.TryGetValue(out string? text)) return otherwise;
        if (text == "auto") return GridLength.Auto;
        if (text == "stretch") return new GridLength(1, GridUnitType.Star);
        return Pixels(text) is { } px ? new GridLength(px) : double.TryParse(text, CultureInfo.InvariantCulture, out part) ? new GridLength(Math.Clamp(part, 0, 1000), GridUnitType.Star) : otherwise;
    }

    private Grid Facts(JsonObject e)
    {
        var grid = new Grid();
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto, MaxWidth = 180 });
        grid.ColumnDefinitions.Add(new ColumnDefinition());
        foreach (JsonObject f in Objects(e["facts"]))
        {
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            foreach ((string key, int column) in new[] { ("title", 0), ("value", 1) })
            {
                TextBlock t = Words(new JsonObject { ["wrap"] = true, ["weight"] = column == 0 ? "bolder" : null }, Str(f, key) ?? "");
                t.Margin = new Thickness(0, 0, column == 0 ? 14 : 0, 4);
                Grid.SetRow(t, grid.RowDefinitions.Count - 1);
                Grid.SetColumn(t, column);
                grid.Children.Add(t);
            }
        }
        return grid;
    }

    private Grid Table(JsonObject e, int depth)
    {
        var grid = new Grid();
        bool lines = e["showGridLines"] is not JsonValue v || !v.TryGetValue(out bool on) || on, header = e["firstRowAsHeader"] is not JsonValue h || !h.TryGetValue(out on) || on;
        foreach (JsonObject c in Objects(e["columns"])) grid.ColumnDefinitions.Add(new ColumnDefinition { Width = Wide(c["width"], new GridLength(1, GridUnitType.Star)) });
        foreach (JsonObject row in Objects(e["rows"]))
        {
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            int at = 0, number = grid.RowDefinitions.Count - 1;
            foreach (JsonObject cell in Objects(row["cells"]))
            {
                if (at >= grid.ColumnDefinitions.Count) break;
                var box = new Border { Child = Stack(cell["items"], depth), Padding = new Thickness(8, 5, 8, 5), BorderBrush = _brush("Stroke"), BorderThickness = new Thickness(lines ? 0.5 : 0) };
                if (header && number == 0) { box.Background = _brush("Panel2"); TextElement.SetFontWeight(box, FontWeights.SemiBold); }
                Grid.SetRow(box, number);
                Grid.SetColumn(box, at++);
                grid.Children.Add(box);
            }
        }
        return grid;
    }

    // ---------------------------------------------------------------- reading what somebody else wrote

    private static IEnumerable<JsonObject> Objects(JsonNode? list) => (list as JsonArray)?.OfType<JsonObject>() ?? [];
    private static string? Str(JsonObject e, string key) => e[key] is not JsonValue v ? null : v.TryGetValue(out string? s) ? s : v.ToJsonString();
    private static bool Flag(JsonObject e, string key) => e[key] is JsonValue v && v.TryGetValue(out bool b) && b;
    private static double? Num(JsonObject e, string key) =>
        e[key] is not JsonValue v ? null : v.TryGetValue(out double d) ? d : v.TryGetValue(out string? s) && double.TryParse(s, CultureInfo.InvariantCulture, out d) ? d : null;
    private static double? Pixels(string? s) =>
        s is not null && s.EndsWith("px", StringComparison.OrdinalIgnoreCase) && double.TryParse(s[..^2], CultureInfo.InvariantCulture, out double d) && double.IsFinite(d) ? Math.Clamp(d, 0, 2000) : null;
    private static HorizontalAlignment Side(string? s) => s?.ToLowerInvariant() switch { "center" => HorizontalAlignment.Center, "right" => HorizontalAlignment.Right, _ => HorizontalAlignment.Left };
    private static double Gap(string? s) => s?.ToLowerInvariant() switch { "none" => 0, "small" => 4, "medium" => 14, "large" => 20, "extralarge" => 28, "padding" => 16, _ => 9 };
}
