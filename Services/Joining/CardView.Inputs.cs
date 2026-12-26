using System.Globalization;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace ScarlettLauncher.Services.Joining;

/// <summary>What the player can write or press. The checks help the player: the server looks at the answer again.</summary>
public sealed partial class CardView
{
    /// <param name="Wrong">What is wrong with what it has now, or null.</param>
    private sealed record Field(string Id, Func<string> Value, Func<string?> Wrong, TextBlock Note, FrameworkElement Shown);

    private readonly List<Field> _fields = [];
    private readonly List<Button> _buttons = [];

    /// <summary>While an answer travels, it cannot be sent again.</summary>
    public void Enable(bool on) { foreach (Button b in _buttons) b.IsEnabled = on; }

    private FrameworkElement? Input(string type, JsonObject e)
    {
        string id = Str(e, "id") ?? "", start = Str(e, "value") ?? "";
        FrameworkElement control;
        Func<string> value;
        Func<string?> wrong = () => null;
        switch (type)
        {
            case "Input.Text" when Str(e, "style")?.ToLowerInvariant() == "password":
            {
                var box = new PasswordBox { Password = start, MaxLength = Longest(e) };
                (control, value) = (box, () => box.Password);
                break;
            }
            case "Input.Text":
            {
                var box = new TextBox { Text = start, Style = _style("Field"), MaxLength = Longest(e) };
                if (Flag(e, "isMultiline")) (box.Height, box.AcceptsReturn, box.TextWrapping, box.VerticalContentAlignment) = (84, true, TextWrapping.Wrap, VerticalAlignment.Top);
                (control, value) = (box, () => box.Text);
                if (Str(e, "regex") is { Length: > 0 } pattern) wrong = () => box.Text.Length == 0 || Fits(pattern, box.Text) ? null : I18n.T("str.online.door_not_valid");
                break;
            }
            case "Input.Number":
            {
                var box = new TextBox { Text = start, Style = _style("Field"), MaxLength = 32 };
                (control, value) = (box, () => box.Text.Trim().Replace(',', '.'));
                wrong = () =>
                {
                    if (value().Length == 0) return null;
                    bool fine = double.TryParse(value(), NumberStyles.Float, CultureInfo.InvariantCulture, out double n) && double.IsFinite(n);
                    return fine && !(n < Num(e, "min")) && !(n > Num(e, "max")) ? null : Between(e, Str(e, "min"), Str(e, "max"));
                };
                break;
            }
            case "Input.Date":
            {
                var box = new DatePicker { SelectedDate = Day(start), DisplayDateStart = Day(Str(e, "min")), DisplayDateEnd = Day(Str(e, "max")), Height = 32, Background = _brush("Panel2"), BorderBrush = _brush("Stroke"), Foreground = _brush("Text"), Padding = new Thickness(6, 4, 2, 2) };
                var inside = new Style(typeof(System.Windows.Controls.Primitives.DatePickerTextBox));
                inside.Setters.Add(new Setter(Control.BackgroundProperty, _brush("Panel2")));
                inside.Setters.Add(new Setter(Control.ForegroundProperty, _brush("Text")));
                // Its own look has a white frame that no colour changes: only the text stays.
                inside.Setters.Add(new Setter(Control.TemplateProperty, new ControlTemplate(typeof(System.Windows.Controls.Primitives.DatePickerTextBox)) { VisualTree = new FrameworkElementFactory(typeof(ScrollViewer), "PART_ContentHost") }));
                inside.Setters.Add(new Setter(System.Windows.Controls.Primitives.TextBoxBase.CaretBrushProperty, _brush("Text")));
                box.Resources[typeof(System.Windows.Controls.Primitives.DatePickerTextBox)] = inside;
                (control, value) = (box, () => box.SelectedDate?.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture) ?? "");
                break;
            }
            case "Input.Time":
            {
                var box = new TextBox { Text = start, Style = _style("Field"), MaxLength = 5, ToolTip = "HH:MM" };
                (control, value) = (box, () => TimeOnly.TryParse(box.Text, CultureInfo.InvariantCulture, out TimeOnly t) ? t.ToString("HH:mm", CultureInfo.InvariantCulture) : box.Text.Trim());
                wrong = () => value().Length == 0 || TimeOnly.TryParseExact(value(), "HH:mm", out _) && !(string.CompareOrdinal(value(), Str(e, "min") ?? "") < 0) && !(Str(e, "max") is { } max && string.CompareOrdinal(value(), max) > 0)
                    ? null : Between(e, Str(e, "min") ?? "00:00", Str(e, "max") ?? "23:59");
                break;
            }
            case "Input.Toggle":
            {
                string on = Str(e, "valueOn") ?? "true", off = Str(e, "valueOff") ?? "false";
                var box = new CheckBox { Content = Line(Str(e, "title") ?? ""), IsChecked = start == on };
                (control, value) = (box, () => box.IsChecked == true ? on : off);
                if (Flag(e, "isRequired")) wrong = () => box.IsChecked == true ? null : I18n.T("str.online.door_required");
                break;
            }
            case "Input.ChoiceSet": (control, value) = Choices(e, start); break;
            default: return null;
        }
        if (Flag(e, "isRequired"))
        {
            Func<string?> others = wrong;
            wrong = () => value().Trim().Length == 0 ? I18n.T("str.online.door_required") : others();
        }
        var note = new TextBlock { Style = _style("Small"), Foreground = _brush("Err"), Visibility = Visibility.Collapsed, Margin = new Thickness(0, 3, 0, 0) };
        var all = new StackPanel();
        if (Str(e, "label") is { Length: > 0 } label) all.Children.Add(new TextBlock { Text = Flag(e, "isRequired") ? label + " *" : label, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 0, 0, 4) });
        else if (Flag(e, "isRequired") && type != "Input.Toggle") control.ToolTip = I18n.T("str.online.door_required");
        all.Children.Add(control);
        if (Str(e, "placeholder") is { Length: > 0 } hint && type != "Input.ChoiceSet") all.Children.Add(new TextBlock { Text = hint, Style = _style("Small"), Margin = new Thickness(0, 3, 0, 0) });
        all.Children.Add(note);
        if (id.Length > 0) _fields.Add(new Field(id, value, () => wrong() is { } w ? Str(e, "errorMessage") ?? w : null, note, all));
        return all;
    }

    private TextBlock Line(string text) => Words(new JsonObject { ["wrap"] = true }, text);
    private static int Longest(JsonObject e) => Num(e, "maxLength") is > 0 and < JoinDoor.MaxAnswerBytes and var n ? (int)n : JoinDoor.MaxAnswerBytes;
    private static DateTime? Day(string? s) => DateTime.TryParseExact(s, "yyyy-MM-dd", CultureInfo.InvariantCulture, DateTimeStyles.None, out DateTime d) ? d : null;
    private static string Between(JsonObject e, string? min, string? max) =>
        min is null && max is null ? I18n.T("str.online.door_not_valid") : I18n.F("str.online.door_between_fmt", min ?? "...", max ?? "...");

    private static bool Fits(string pattern, string text)
    {
        try { return Regex.IsMatch(text, pattern, RegexOptions.None, TimeSpan.FromMilliseconds(100)); }
        catch (Exception ex) when (ex is ArgumentException or RegexMatchTimeoutException) { return true; }  // the server decides
    }

    private (FrameworkElement, Func<string>) Choices(JsonObject e, string start)
    {
        bool many = Flag(e, "isMultiSelect");
        (string Title, string Value)[] all = [.. Objects(e["choices"]).Take(MaxElements).Select(c => (Str(c, "title") ?? "", Str(c, "value") ?? ""))];
        string[] chosen = many ? start.Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries) : [start];
        if (many || Str(e, "style")?.ToLowerInvariant() == "expanded")
        {
            var panel = new StackPanel();
            string group = Guid.NewGuid().ToString("N");
            var boxes = new List<(System.Windows.Controls.Primitives.ToggleButton Box, string Value)>();
            foreach ((string title, string value) in all)
            {
                System.Windows.Controls.Primitives.ToggleButton box = many ? new CheckBox() : new RadioButton { GroupName = group, Foreground = _brush("Text"), Margin = new Thickness(0, 4, 0, 4) };
                (box.Content, box.IsChecked) = (Line(title), chosen.Contains(value));
                boxes.Add((box, value));
                panel.Children.Add(box);
            }
            return (panel, () => string.Join(',', boxes.Where(b => b.Box.IsChecked == true).Select(b => b.Value)));
        }
        var list = new ComboBox { ToolTip = Str(e, "placeholder") };
        foreach ((string title, string _) in all) list.Items.Add(title);
        list.SelectedIndex = Array.FindIndex(all, c => c.Value == start && start.Length > 0);
        return (list, () => list.SelectedIndex >= 0 ? all[list.SelectedIndex].Value : "");
    }

    // ---------------------------------------------------------------- buttons

    private StackPanel? Actions(JsonNode? list, int depth)
    {
        if (depth > MaxDepth) return null;
        var all = new StackPanel { Margin = new Thickness(0, 10, 0, 0) };
        var row = new WrapPanel();
        all.Children.Add(row);
        foreach (JsonObject a in Objects(list))
        {
            if (++_drawn > MaxElements) break;
            JsonObject act = a;
            if (Str(act, "type") is not ("Action.Submit" or "Action.Execute" or "Action.OpenUrl" or "Action.ShowCard" or "Action.ToggleVisibility"))
            {
                if (act["fallback"] is not JsonObject other) continue;
                act = other;
            }
            bool main = Str(act, "style")?.ToLowerInvariant() == "positive" || row.Children.Count == 0 && Str(act, "type") is "Action.Submit" or "Action.Execute";
            var button = new Button { Content = Str(act, "title") ?? "...", Style = _style(main ? "BtnAccent" : "Btn"), Margin = new Thickness(0, 0, 8, 8), ToolTip = Str(act, "tooltip"), IsDefault = main && row.Children.Count == 0 };
            StackPanel? inner = null;
            if (Str(act, "type") == "Action.ShowCard" && act["card"] is JsonObject card)
            {
                inner = new StackPanel { Visibility = Visibility.Collapsed, Margin = new Thickness(0, 4, 0, 0) };
                Fill(inner, card, depth + 1);
                all.Children.Add(inner);
            }
            button.Click += (_, _) => Run(act, inner);
            if (Str(act, "type") is "Action.Submit" or "Action.Execute") _buttons.Add(button);
            Name(act, button);
            row.Children.Add(button);
        }
        return row.Children.Count > 0 ? all : null;
    }

    private FrameworkElement Clickable(Border box, JsonObject act)
    {
        box.Cursor = Cursors.Hand;
        box.Background ??= System.Windows.Media.Brushes.Transparent;
        box.MouseLeftButtonUp += (_, args) => { args.Handled = true; Run(act, null); };
        return box;
    }

    private void Run(JsonObject act, StackPanel? inner)
    {
        switch (Str(act, "type"))
        {
            case "Action.Submit" or "Action.Execute": Submit(act); break;
            case "Action.OpenUrl" when CardText.Web(Str(act, "url")) is { } url: LinkAsked?.Invoke(url); break;
            case "Action.ShowCard" when inner is not null: Flip(inner, null); break;
            case "Action.ToggleVisibility":
                foreach (JsonNode? target in act["targetElements"] as JsonArray ?? [])
                {
                    string? id = target is JsonObject o ? Str(o, "elementId") : target is JsonValue v && v.TryGetValue(out string? s) ? s : null;
                    bool? to = target is JsonObject t && t["isVisible"] is JsonValue w && w.TryGetValue(out bool shown) ? shown : null;
                    if (id is not null && _named.TryGetValue(id, out var all)) foreach (UIElement one in all) Flip(one, to);
                }
                break;
        }
    }

    private static void Flip(UIElement e, bool? to) => e.Visibility = to ?? e.Visibility != Visibility.Visible ? Visibility.Visible : Visibility.Collapsed;

    /// <summary>The data of the button, over it each field, and which button it was.</summary>
    private void Submit(JsonObject act)
    {
        bool fields = Str(act, "associatedInputs")?.ToLowerInvariant() != "none", right = true;
        JsonObject answer = act["data"] is JsonObject data ? (JsonObject)data.DeepClone() : [];
        foreach (Field f in fields ? _fields : [])
        {
            string? wrong = Hidden(f.Shown) ? null : f.Wrong();
            (f.Note.Text, f.Note.Visibility) = (wrong ?? "", wrong is null ? Visibility.Collapsed : Visibility.Visible);
            right &= wrong is null;
            answer[f.Id] = f.Value();
        }
        if (!right) return;
        if (Str(act, "id") is { } id) answer["submitId"] = id;
        Submitted?.Invoke(answer);
    }

    /// <summary>What the player cannot see cannot be asked of it.</summary>
    private static bool Hidden(FrameworkElement e)
    {
        for (DependencyObject? at = e; at is not null; at = LogicalTreeHelper.GetParent(at)) if (at is UIElement { Visibility: not Visibility.Visible }) return true;
        return false;
    }
}
