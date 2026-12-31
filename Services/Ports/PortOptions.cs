using System.Globalization;

namespace ScarlettLauncher.Services;

public enum PortOptionKind { Choice, Toggle, Number }

/// <summary>One setting that the engines of the larp family share, under their own prefix.</summary>
public sealed record PortOption(
    string Key, string Group, PortOptionKind Kind, string[] Values,
    double Min = 0, double Max = 0, string[]? NotIn = null)
{
    public string LabelKey => $"str.portopt.{Key.ToLowerInvariant()}";
    public string TipKey => $"str.portopt.{Key.ToLowerInvariant()}.tip";
}

/// <summary>What the player chose for one port. An empty value leaves the port as its developer made it.</summary>
public sealed class PortSettings
{
    public Dictionary<string, string> Options { get; set; } = new(StringComparer.OrdinalIgnoreCase);
    public string StreamBudget { get; set; } = "";
    public string CardBudget { get; set; } = "";
    public string ExtraArgs { get; set; } = "";

    /// <summary>Extra variables, one <c>NAME=value</c> per line.</summary>
    public string Variables { get; set; } = "";
    public bool PreferOwnLauncher { get; set; }

    [System.Text.Json.Serialization.JsonIgnore]
    public bool IsEmpty => Options.Count == 0 && StreamBudget.Length == 0 && CardBudget.Length == 0
        && ExtraArgs.Length == 0 && Variables.Length == 0 && !PreferOwnLauncher;
}

/// <summary>
/// The settings and values that mean the same in every documented engine of the family. A value that some engine
/// does not know names it in <see cref="PortOption.NotIn"/>: an engine told something it cannot read may not start.
/// </summary>
public static class PortOptions
{
    public static readonly string[] Groups = ["image", "frames", "screen", "controls", "extra"];

    public static readonly IReadOnlyList<PortOption> All =
    [
        new("UPSCALER", "image", PortOptionKind.Choice, ["off", "dlss", "fsr", "dittosr", "xess"]),
        new("UPSCALER_SCALE", "image", PortOptionKind.Choice, ["native", "ultra quality", "quality", "balanced", "performance", "ultra performance"]),
        new("DLSS_PRESET", "image", PortOptionKind.Choice, ["K", "L", "M"]),
        new("SHARPENING", "image", PortOptionKind.Number, [], 0, 1),
        new("TEXTURE_DETAIL", "image", PortOptionKind.Choice, ["0", "1", "2"]),
        new("EXPOSURE", "image", PortOptionKind.Number, [], -2, 2),
        new("FRAME_RATE", "frames", PortOptionKind.Choice, ["30", "40", "60", "120"]),
        new("FRAME_GENERATION", "frames", PortOptionKind.Choice, ["off", "2x", "3x", "4x", "5x", "6x"]),
        new("FRAME_GENERATOR", "frames", PortOptionKind.Choice, ["dlss", "fsr", "mvfg", "ditto"]),
        new("REFLEX", "frames", PortOptionKind.Choice, ["off", "on", "boost"]),
        new("ANTILAG2", "frames", PortOptionKind.Toggle, ["1", "0"]),
        new("MFG_UNLOCKER", "frames", PortOptionKind.Toggle, ["1", "0"]),
        new("RESOLUTION", "screen", PortOptionKind.Choice, ["3840x2160", "2560x1440", "1920x1080", "1664x936", "1280x720"]),
        new("DISPLAY_MODE", "screen", PortOptionKind.Choice, ["borderless", "windowed"]),
        new("STRETCH", "screen", PortOptionKind.Toggle, ["1", "0"]),
        new("HDR", "screen", PortOptionKind.Toggle, ["1", "0"]),
        new("HDR_MAX_NITS", "screen", PortOptionKind.Number, [], 200, 10000),
        new("HDR_PAPER_WHITE", "screen", PortOptionKind.Number, [], 80, 500),
        new("CONTROLS", "controls", PortOptionKind.Choice, ["auto", "mnk", "pad"], NotIn: ["DARNER"]),
        new("MOUSE_SENS", "controls", PortOptionKind.Number, [], 0.1, 5),
        new("MOUSE_INVERT_Y", "controls", PortOptionKind.Toggle, ["1", "0"]),
        new("VEHICLE_AUTO_CENTER", "controls", PortOptionKind.Toggle, ["1", "0"]),
        new("KEYBOARD_DRIVING", "controls", PortOptionKind.Toggle, ["1", "0"], NotIn: ["DARNER"]),
        new("PROMPTS", "controls", PortOptionKind.Choice, ["auto", "xbox", "playstation", "keys"]),
        new("FIRST_PERSON", "extra", PortOptionKind.Toggle, ["1", "0"]),
        new("PERF_OVERLAY", "extra", PortOptionKind.Choice, ["mini", "1", "0"], NotIn: ["LEONIDA"]),
        new("HUD_SCALE", "extra", PortOptionKind.Choice, ["50%", "75%", "100%", "125%", "150%"]),
        new("LANGUAGE", "extra", PortOptionKind.Choice, ["auto", "en", "es", "de", "fr", "pl", "pt-BR", "ru", "tr", "zh-CN", "zh-TW"]),
        new("SKIP_BINK", "extra", PortOptionKind.Choice, ["0", "1", "all"]),
    ];

    /// <summary>Engines whose documentation leaves XeSS out of the list of upscalers.</summary>
    private static readonly HashSet<string> WithoutXess = new(StringComparer.OrdinalIgnoreCase) { "VCRR", "MERLIN" };

    /// <summary>What this port can be told. With its program at hand, only what its program reads.</summary>
    public static IReadOnlyList<PortOption> For(RunnerProfile port, PortCapabilities? capabilities)
    {
        if (!port.IsLarpCompatible) return [];
        string prefix = port.VariablePrefix;
        return
        [
            .. All.Where(o => o.NotIn?.Contains(prefix, StringComparer.OrdinalIgnoreCase) != true)
                .Where(o => capabilities is null || capabilities.Options.Count == 0 || capabilities.Options.Contains(o.Key))
                .Select(o => o.Key == "UPSCALER" && WithoutXess.Contains(prefix) ? o with { Values = [.. o.Values.Where(v => v != "xess")] } : o),
        ];
    }

    /// <summary>The value ready for the engine, or null when it is not one that it can be given.</summary>
    public static string? Clean(PortOption option, string? value)
    {
        string text = (value ?? "").Trim();
        if (text.Length == 0) return null;
        if (option.Kind != PortOptionKind.Number)
            return option.Values.FirstOrDefault(v => v.Equals(text, StringComparison.OrdinalIgnoreCase));
        return double.TryParse(text.Replace(',', '.'), NumberStyles.Float, CultureInfo.InvariantCulture, out double number)
               && number >= option.Min && number <= option.Max
            ? number.ToString("0.###", CultureInfo.InvariantCulture)
            : null;
    }

    /// <summary>Reads the free variables. A line that is not <c>NAME=value</c> is told back instead of dropped.</summary>
    public static (Dictionary<string, string> Variables, List<string> Wrong) ReadVariables(string? text)
    {
        var variables = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var wrong = new List<string>();
        foreach (string raw in (text ?? "").Split('\n'))
        {
            string line = raw.Trim();
            if (line.Length == 0 || line.StartsWith('#')) continue;
            int equals = line.IndexOf('=');
            string name = equals > 0 ? line[..equals].Trim() : "";
            bool valid = name.Length is > 0 and <= 100
                && name.All(c => char.IsAsciiLetterOrDigit(c) || c == '_') && !char.IsAsciiDigit(name[0])
                && name.Contains('_') && !name.StartsWith("SCARLETT_", StringComparison.OrdinalIgnoreCase);
            if (valid) variables[name] = line[(equals + 1)..].Trim().Trim('"');
            else wrong.Add(line);
        }
        return (variables, wrong);
    }
}
