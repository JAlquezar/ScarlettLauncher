using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>What a person reads comes from locales, in the three languages. A sentence written in the code fails here with its place; the lines of the log may stay.</summary>
public sealed partial class WrittenTextTests
{
    /// <summary>Tables with the three languages side by side, and lists that somebody else can change: theirs is shown only when locales has nothing for that id.</summary>
    private static readonly string[] Apart = ["MainWindow.Keybinds.cs", "CharacterCatalog.cs", "PortDefinitions.cs", "ModCatalog.cs", "OnlineService.cs"];

    [GeneratedRegex("\"[^\"\\n]*[áéíóúñãõç¿¡ÁÉÍÓÚÑ][^\"\\n]*\"")] private static partial Regex Sentence();
    [GeneratedRegex(@"""(?<key>str\.[\w.]*[^\W_])""")] private static partial Regex Key();

    private static string Repo
    {
        get
        {
            DirectoryInfo at = new(AppContext.BaseDirectory);
            while (!File.Exists(Path.Combine(at.FullName, "ScarlettLauncher.csproj"))) at = at.Parent!;
            return at.FullName;
        }
    }

    private static IEnumerable<(string File, int Line, string Text)> Code() =>
        from file in Directory.EnumerateFiles(Repo, "*.cs", SearchOption.AllDirectories)
        let name = Path.GetRelativePath(Repo, file).Replace('\\', '/')
        where !Regex.IsMatch(name, "(^|/)(obj|bin|tests|tools|native)/")
        from line in File.ReadLines(file).Select((text, at) => (name, at + 1, text))
        select line;

    private static Dictionary<string, string> Texts(string language)
    {
        using JsonDocument pack = JsonDocument.Parse(File.ReadAllText(Path.Combine(Repo, "locales", language + ".json")));
        return pack.RootElement.GetProperty("strings").EnumerateObject().ToDictionary(p => p.Name, p => p.Value.GetString() ?? "");
    }

    [Fact]
    public void NoSentence_IsWrittenInTheCode() =>
        Assert.Empty(from c in Code()
                     where !Apart.Contains(Path.GetFileName(c.File)) && Sentence().Match(c.Text) is { Success: true } m && !m.Value.StartsWith("\"[", StringComparison.Ordinal)
                     select $"{c.File}:{c.Line} {c.Text.Trim()}");

    [Theory, InlineData("en"), InlineData("es"), InlineData("pt")]
    public void EveryText_ThatTheCodeAsksFor_IsThere(string language)
    {
        Dictionary<string, string> texts = Texts(language);
        Assert.Empty(from c in Code() from Match m in Key().Matches(c.Text) where !texts.ContainsKey(m.Groups["key"].Value) select $"{c.File}:{c.Line} {m.Groups["key"].Value}");
    }

    [Theory, InlineData("es"), InlineData("pt")]
    public void TheValues_GoInTheSamePlaces(string language)
    {
        static string Places(string text) => string.Join(' ', Regex.Matches(text, @"\{\d+(:[^}]*)?\}").Select(m => m.Value).Distinct().Order());
        Dictionary<string, string> texts = Texts(language);
        Assert.Empty(Texts("en").Where(e => Places(e.Value) != Places(texts[e.Key])).Select(e => $"{e.Key}: {e.Value} | {texts[e.Key]}"));
    }

    [Fact]
    public void WhatComesFromAList_HasOurText_ForWhatWeKnow()
    {
        Dictionary<string, string> texts = Texts("en");
        IEnumerable<string> asked = PortDefinitions.Current().Concat(PortDefinitions.Retired()).Concat(PortDefinitions.FoundOnly()).Select(p => "str.portdesc." + p.Id)
            .Concat(ModCatalog.BuiltInMods().Select(m => "str.moddesc." + m.Id)).Concat(OnlineDirectory.BuiltInServers().Select(s => "str.serverdesc." + s.Id));
        Assert.Empty(asked.Where(k => !texts.ContainsKey(k)));
        Assert.Equal("theirs", I18n.Or("str.moddesc.of-somebody", "theirs"));
    }
}
