using System.Globalization;
using System.IO;

namespace ScarlettLauncher.Services.InGame;

/// <summary>
/// What the player changes inside the game. The names are the ones of the session file. While the launcher is closed the plugin keeps
/// the changes in a file next to it, and they are taken from there.
/// </summary>
public static class GameSettings
{
    public const string FileName = "scarlett_choices.txt";
    private const int MaxFileBytes = 16 << 10;

    public static readonly string[] PadCombos =
        ["none", "lb_up", "lb_down", "lb_left", "lb_right", "rb_up", "rb_down", "rb_left", "rb_right", "back", "touchpad", "l3_r3"];
    private static readonly string[] NamedKeys = ["NONE", "TAB", "INSERT", "HOME", "END", "PAGEUP", "PAGEDOWN", "TILDE"];

    private static readonly Dictionary<string, Func<AppConfig, string, bool>> Known = new(StringComparer.Ordinal)
    {
        ["keyChat"] = Key((k, v) => k.KeyChat = v),
        ["keyScoreboard"] = Key((k, v) => k.KeyScoreboard = v),
        ["keyCharacter"] = Key((k, v) => k.KeyCharacter = v),
        ["keyShop"] = Key((k, v) => k.KeyShop = v),
        ["keyVoicePtt"] = Key((k, v) => k.KeyVoicePtt = v),
        ["keyVoiceRadio"] = Key((k, v) => k.KeyVoiceRadio = v),
        ["keyMenu"] = Key((k, v) => k.KeyMenu = v),
        ["padChat"] = Pad((k, v) => k.PadChat = v),
        ["padScoreboard"] = Pad((k, v) => k.PadScoreboard = v),
        ["padCharacter"] = Pad((k, v) => k.PadCharacter = v),
        ["padShop"] = Pad((k, v) => k.PadShop = v),
        ["padVoice"] = Pad((k, v) => k.PadVoice = v),
        ["voiceEnabled"] = Switch((c, on) => c.VoiceEnabled = on),
        ["voicePushToTalk"] = Switch((c, on) => c.VoicePushToTalk = on),
        ["voiceVolume"] = Number(0, 150, (c, n) => c.VoiceVolume = n),
        ["voiceRangeMeters"] = Number(10, 120, (c, n) => c.VoiceRangeMeters = n),
        ["homeGuard"] = Switch((c, on) => c.ProtectHomeNetwork = on),
        ["returnsAlone"] = Switch((c, on) => c.ReturnAfterRestart = on),
        ["askDownload"] = Switch((c, on) => c.AskBeforeDownloading = on),
        ["pingServers"] = Switch((c, on) => c.PingServers = on),
        ["streamerPrivacy"] = Switch((c, on) => c.StreamerPrivacyMode = on),
        ["textSize"] = Number(100, 130, (c, n) => c.TextSize = n),
        ["language"] = (c, v) => Put(I18n.BuiltInCodes.Contains(v), () => c.Language = v),
    };

    /// <summary>As they are now, with the same names and written in the same way.</summary>
    public static SortedDictionary<string, string> Of(AppConfig c, string language) => new(StringComparer.Ordinal)
    {
        ["keyChat"] = c.Keybinds.KeyChat, ["keyScoreboard"] = c.Keybinds.KeyScoreboard, ["keyCharacter"] = c.Keybinds.KeyCharacter, ["keyShop"] = c.Keybinds.KeyShop,
        ["keyVoicePtt"] = c.Keybinds.KeyVoicePtt, ["keyVoiceRadio"] = c.Keybinds.KeyVoiceRadio, ["keyMenu"] = c.Keybinds.KeyMenu,
        ["padChat"] = c.Keybinds.PadChat, ["padScoreboard"] = c.Keybinds.PadScoreboard, ["padCharacter"] = c.Keybinds.PadCharacter, ["padShop"] = c.Keybinds.PadShop, ["padVoice"] = c.Keybinds.PadVoice,
        ["voiceEnabled"] = Said(c.VoiceEnabled), ["voicePushToTalk"] = Said(c.VoicePushToTalk), ["voiceVolume"] = Said(c.VoiceVolume), ["voiceRangeMeters"] = Said(c.VoiceRangeMeters),
        ["homeGuard"] = Said(c.ProtectHomeNetwork), ["returnsAlone"] = Said(c.ReturnAfterRestart), ["askDownload"] = Said(c.AskBeforeDownloading), ["pingServers"] = Said(c.PingServers),
        ["streamerPrivacy"] = Said(c.StreamerPrivacyMode), ["language"] = language, ["textSize"] = Said(c.TextSize),
    };
    private static string Said(bool on) => on ? "true" : "false";
    private static string Said(int n) => n.ToString(CultureInfo.InvariantCulture);

    /// <returns>The names that the plugin does not have to keep any more: the ones that were taken, and the ones that nobody here knows.</returns>
    public static List<string> Apply(AppConfig config, IEnumerable<KeyValuePair<string, string>> values)
    {
        var done = new List<string>();
        foreach ((string name, string value) in values)
        {
            if (Known.TryGetValue(name, out var set)) set(config, value ?? "");
            done.Add(name);
        }
        return done;
    }

    /// <summary>What was changed while the launcher was closed.</summary>
    public static bool TakeFile(AppConfig config, string modsDirectory)
    {
        string path = Path.Combine(modsDirectory, FileName);
        try
        {
            if (!File.Exists(path) || new FileInfo(path).Length > MaxFileBytes) return false;
            var values = from line in File.ReadAllLines(path)
                         let cut = line.IndexOf('=')
                         where cut > 0
                         select KeyValuePair.Create(line[..cut].Trim(), line[(cut + 1)..].Trim());
            bool any = Apply(config, values.ToList()).Count > 0;
            File.Delete(path);
            return any;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return false; }  // the game is writing it: another time
    }

    public static bool IsKey(string name) =>
        NamedKeys.Contains(name)
        || name.Length == 1 && (char.IsAsciiLetterUpper(name[0]) || char.IsAsciiDigit(name[0]))
        || name.Length is 2 or 3 && name[0] == 'F' && name[1] != '0' && int.TryParse(name.AsSpan(1), NumberStyles.None, CultureInfo.InvariantCulture, out int n) && n is >= 1 and <= 12;

    private static Func<AppConfig, string, bool> Key(Action<OnlineKeybinds, string> set) => (c, v) => Put(IsKey(v), () => set(c.Keybinds, v));
    private static Func<AppConfig, string, bool> Pad(Action<OnlineKeybinds, string> set) => (c, v) => Put(PadCombos.Contains(v), () => set(c.Keybinds, v));
    private static Func<AppConfig, string, bool> Switch(Action<AppConfig, bool> set) => (c, v) => Put(v is "true" or "false", () => set(c, v == "true"));
    private static Func<AppConfig, string, bool> Number(int least, int most, Action<AppConfig, int> set) =>
        (c, v) => int.TryParse(v, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out int n) && Put(true, () => set(c, Math.Clamp(n, least, most)));
    private static bool Put(bool fits, Action set) { if (fits) set(); return fits; }
}
