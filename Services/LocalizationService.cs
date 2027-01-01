using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Text.Json;
using System.Windows;

namespace ScarlettLauncher.Services;

public sealed record LocaleDescriptor(string Code, string Name, string NativeName, string Authors, string Source)
{
    public string DisplayLabel =>
        string.Equals(Name, NativeName, StringComparison.OrdinalIgnoreCase)
            ? $"{Name} ({Code})"
            : $"{NativeName} / {Name} ({Code})";
}

internal sealed class LocalePack
{
    public LocaleMeta? _meta { get; set; }
    public Dictionary<string, string>? Strings { get; set; }
}

internal sealed class LocaleMeta
{
    public string Code { get; set; } = "";
    public string Name { get; set; } = "";
    public string NativeName { get; set; } = "";
    public string Authors { get; set; } = "";
}

/// <summary>
/// Runtime JSON localization with embedded EN/ES defaults, automatic discovery of drop-in
/// community packs in <c>locales\</c>, live WPF <see cref="ResourceDictionary"/> updates,
/// and English fallback for missing keys.
/// </summary>
public static class I18n
{
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNameCaseInsensitive = true,
        ReadCommentHandling = JsonCommentHandling.Skip,
        AllowTrailingCommas = true,
    };

    /// <summary>The ones that come inside the program, in the order of the button that changes them.</summary>
    public static IReadOnlyList<string> BuiltInCodes { get; } = ["en", "es", "pt"];

    private static readonly Dictionary<string, string> ActiveStrings = new(StringComparer.OrdinalIgnoreCase);
    private static readonly Dictionary<string, string> FallbackStrings = new(StringComparer.OrdinalIgnoreCase);
    private static ResourceDictionary? _activeResourceDict;

    /// <summary>Before a language is chosen, and with a pack from an older version, the text exists too.</summary>
    private static readonly Lazy<Dictionary<string, string>> BuiltIn = new(() =>
        TryLoadEmbedded("en", out LocalePack? pack) && pack?.Strings is { } strings ? new(strings, StringComparer.OrdinalIgnoreCase) : []);

    public static event Action? LanguageChanged;

    public static string CurrentCode { get; private set; } = "es";

    /// <summary>The one of <see cref="BuiltInCodes"/> that the texts are in: a pack of somebody else counts as English.</summary>
    public static string BuiltInCode => BuiltInCodes.FirstOrDefault(c => CurrentCode.StartsWith(c, StringComparison.OrdinalIgnoreCase)) ?? "en";

    public static string NextBuiltIn(string code) => BuiltInCodes[(BuiltInCodes.ToList().IndexOf(code) + 1) % BuiltInCodes.Count];
    public static string AppLocalesDir => Path.Combine(AppContext.BaseDirectory, "locales");
    public static string UserLocalesDir => Path.Combine(LauncherProfile.MainDir, "locales");

    public static IReadOnlyList<LocaleDescriptor> DiscoverLocales(string? extraDir = null)
    {
        var map = new Dictionary<string, (LocaleDescriptor Desc, LocalePack Pack)>(StringComparer.OrdinalIgnoreCase);

        foreach (string code in BuiltInCodes)
        {
            if (TryLoadEmbedded(code, out LocalePack? pack) && pack is not null)
                RegisterPack(map, code, pack, "built-in");
        }

        ScanDiskDirectory(AppLocalesDir, "app", map);
        ScanDiskDirectory(UserLocalesDir, "user", map);
        if (!string.IsNullOrWhiteSpace(extraDir))
            ScanDiskDirectory(extraDir, "custom", map);

        return map.Values
            .Select(v => v.Desc)
            .OrderBy(d => d.Name, StringComparer.OrdinalIgnoreCase)
            .ToList();
    }

    public static string ResolveCode(string? requested, string? extraDir = null)
    {
        if (!string.IsNullOrWhiteSpace(requested)
            && !string.Equals(requested, "auto", StringComparison.OrdinalIgnoreCase))
        {
            return requested.Trim();
        }

        var available = DiscoverLocales(extraDir).Select(d => d.Code).ToHashSet(StringComparer.OrdinalIgnoreCase);
        CultureInfo ui = CultureInfo.CurrentUICulture;
        if (available.Contains(ui.Name))
            return ui.Name;
        if (available.Contains(ui.TwoLetterISOLanguageName))
            return ui.TwoLetterISOLanguageName;

        return ui.TwoLetterISOLanguageName.Equals("es", StringComparison.OrdinalIgnoreCase) ? "es" : "en";
    }

    public static void Apply(string? requestedCode, string? extraDir = null)
    {
        var map = new Dictionary<string, (LocaleDescriptor Desc, LocalePack Pack)>(StringComparer.OrdinalIgnoreCase);
        foreach (string code in BuiltInCodes)
        {
            if (TryLoadEmbedded(code, out LocalePack? emb) && emb is not null)
                RegisterPack(map, code, emb, "built-in");
        }

        ScanDiskDirectory(AppLocalesDir, "app", map);
        ScanDiskDirectory(UserLocalesDir, "user", map);
        if (!string.IsNullOrWhiteSpace(extraDir))
            ScanDiskDirectory(extraDir, "custom", map);

        string resolved = ResolveCode(requestedCode, extraDir);
        if (!map.ContainsKey(resolved))
            resolved = map.ContainsKey("en") ? "en" : "es";

        FallbackStrings.Clear();
        if (map.TryGetValue("en", out var enEntry) && enEntry.Pack.Strings is not null)
        {
            foreach (var kv in enEntry.Pack.Strings)
                FallbackStrings[kv.Key] = kv.Value;
        }

        ActiveStrings.Clear();
        foreach (var kv in FallbackStrings)
            ActiveStrings[kv.Key] = kv.Value;

        if (map.TryGetValue(resolved, out var target) && target.Pack.Strings is not null)
        {
            foreach (var kv in target.Pack.Strings)
            {
                if (!string.IsNullOrEmpty(kv.Value))
                    ActiveStrings[kv.Key] = kv.Value;
            }
        }

        CurrentCode = resolved;
        UpdateWpfResources();
        LanguageChanged?.Invoke();
    }

    public static string T(string key)
    {
        if (ActiveStrings.TryGetValue(key, out string? val))
            return val;
        if (FallbackStrings.TryGetValue(key, out string? fb) || BuiltIn.Value.TryGetValue(key, out fb))
            return fb;
        return key;
    }

    /// <summary>For what comes from a list that somebody else may have made: our text when there is one, and theirs when there is not.</summary>
    public static string Or(string key, string theirs) => T(key) is { } text && text != key ? text : theirs;

    public static string F(string key, params object?[] args)
    {
        string fmt = T(key);
        try
        {
            return string.Format(CultureInfo.CurrentCulture, fmt, args);
        }
        catch (FormatException)
        {
            return fmt;
        }
    }

    public static string ExportEnglishTemplate()
    {
        Directory.CreateDirectory(UserLocalesDir);
        string dest = Path.Combine(UserLocalesDir, "template-en.json");
        string? raw = ReadEmbeddedText("en");
        if (raw is not null)
        {
            File.WriteAllText(dest, raw);
            return dest;
        }

        string appEn = Path.Combine(AppLocalesDir, "en.json");
        if (File.Exists(appEn))
            File.Copy(appEn, dest, overwrite: true);
        return dest;
    }

    private static void UpdateWpfResources()
    {
        if (Application.Current is null)
            return;

        var dict = new ResourceDictionary();
        foreach (var kv in ActiveStrings)
            dict[kv.Key] = kv.Value;

        var merged = Application.Current.Resources.MergedDictionaries;
        if (_activeResourceDict is not null)
            merged.Remove(_activeResourceDict);

        merged.Add(dict);
        _activeResourceDict = dict;
    }

    private static void ScanDiskDirectory(
        string dir,
        string source,
        Dictionary<string, (LocaleDescriptor Desc, LocalePack Pack)> map)
    {
        if (!Directory.Exists(dir))
            return;

        try
        {
            foreach (string file in Directory.EnumerateFiles(dir, "*.json", SearchOption.TopDirectoryOnly))
            {
                string fileName = Path.GetFileNameWithoutExtension(file);
                if (fileName.StartsWith("template-", StringComparison.OrdinalIgnoreCase))
                    continue;

                try
                {
                    var pack = JsonSerializer.Deserialize<LocalePack>(File.ReadAllText(file), JsonOptions);
                    if (pack?.Strings is { Count: > 0 })
                        RegisterPack(map, fileName, pack, source);
                }
                catch (Exception ex)
                {
                    Debug.WriteLine($"[scarlett] invalid locale file {file}: {ex.Message}");
                }
            }
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] locale dir scan failed ({dir}): {ex.Message}");
        }
    }

    private static void RegisterPack(
        Dictionary<string, (LocaleDescriptor Desc, LocalePack Pack)> map,
        string fallbackCode,
        LocalePack pack,
        string source)
    {
        string code = string.IsNullOrWhiteSpace(pack._meta?.Code) ? fallbackCode : pack._meta.Code.Trim();
        string name = string.IsNullOrWhiteSpace(pack._meta?.Name) ? code.ToUpperInvariant() : pack._meta.Name.Trim();
        string native = string.IsNullOrWhiteSpace(pack._meta?.NativeName) ? name : pack._meta.NativeName.Trim();
        string authors = pack._meta?.Authors?.Trim() ?? "Community";

        LocalePack mergedPack = pack;
        if (map.TryGetValue(code, out var existing) && existing.Pack.Strings is not null)
        {
            var merged = new Dictionary<string, string>(existing.Pack.Strings, StringComparer.OrdinalIgnoreCase);
            if (pack.Strings is not null)
            {
                foreach (var kv in pack.Strings)
                {
                    if (!string.IsNullOrEmpty(kv.Value))
                        merged[kv.Key] = kv.Value;
                }
            }
            mergedPack = new LocalePack { _meta = pack._meta ?? existing.Pack._meta, Strings = merged };
        }

        map[code] = (new LocaleDescriptor(code, name, native, authors, source), mergedPack);
    }

    private static bool TryLoadEmbedded(string code, out LocalePack? pack)
    {
        pack = null;
        string? raw = ReadEmbeddedText(code);
        if (raw is null)
            return false;

        try
        {
            pack = JsonSerializer.Deserialize<LocalePack>(raw, JsonOptions);
            return pack is not null;
        }
        catch
        {
            return false;
        }
    }

    private static string? ReadEmbeddedText(string code)
    {
        Assembly asm = typeof(I18n).Assembly;
        string suffix = $".locales.{code}.json";
        string? resName = asm.GetManifestResourceNames()
            .FirstOrDefault(n => n.EndsWith(suffix, StringComparison.OrdinalIgnoreCase));
        if (resName is null)
            return null;

        using Stream? stream = asm.GetManifestResourceStream(resName);
        if (stream is null)
            return null;

        using var reader = new StreamReader(stream);
        return reader.ReadToEnd();
    }
}
