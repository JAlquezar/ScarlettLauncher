using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>What the plugin says in the game is in the three languages. A new phrase without its Portuguese fails here, with its name.</summary>
public sealed partial class NativeWordsTests
{
    [GeneratedRegex(@"//[^\n]*|/\*.*?\*/|(?<text>""(?:[^""\\\n]|\\.)*"")|'(?:[^'\\\n]|\\.)'|(?<name>[A-Za-z_]\w*(?:::\w+)*)|(?<sign>\S)", RegexOptions.Singleline)] private static partial Regex Token();
    [GeneratedRegex(@"%[-+.\d]*l*[a-zA-Z]|\{\d\}")] private static partial Regex Place();
    [GeneratedRegex(@"^    \{(?<en>""(?:[^""\\]|\\.)*""(?: ""(?:[^""\\]|\\.)*"")*), (?<pt>""(?:[^""\\]|\\.)*""(?: ""(?:[^""\\]|\\.)*"")*)\},$", RegexOptions.Multiline)] private static partial Regex Row();
    [GeneratedRegex(@"(?:camNamesEn\[4\]|kPedCategoryNamesEn\[\w+\]) = \{(?<in>[^}]*)\}")] private static partial Regex Names();
    [GeneratedRegex(@"static_cast<StudioCamZone>\(\d\), (?<en>""[^""]*""), ""[^""]*""\}")] private static partial Regex Clothes();
    [GeneratedRegex(@"(?<key>\w+): '(?<text>(?:[^'\\]|\\.)*)'|\['(?<order>/\w+)'")] private static partial Regex Word();

    private static string Native
    {
        get
        {
            DirectoryInfo at = new(AppContext.BaseDirectory);
            while (!Directory.Exists(Path.Combine(at.FullName, "native", "ScarlettNet"))) at = at.Parent!;
            return Path.Combine(at.FullName, "native", "ScarlettNet");
        }
    }

    private static string Read(string file) => File.ReadAllText(Path.Combine(Native, file)).ReplaceLineEndings("\n");
    private static string[] PlacesOf(string text) => [.. Place().Matches(text).Select(m => m.Value)];

    /// <summary>One or several literals together, as the compiler reads them.</summary>
    private static string Plain(string literals)
    {
        string inside = string.Concat(Token().Matches(literals).Select(m => m.Groups["text"].Value is { Length: > 1 } t ? t[1..^1] + "\0" : ""));
        string bytes = Regex.Replace(inside, @"\\x([0-9A-Fa-f]{2})|\\(.)|\0", m => m.Value == "\0" ? "" : m.Groups[1].Success ? ((char)Convert.ToByte(m.Groups[1].Value, 16)).ToString() : m.Groups[2].Value == "n" ? "\n" : m.Groups[2].Value);
        return Encoding.UTF8.GetString(Encoding.Latin1.GetBytes(bytes));
    }

    /// <summary>The English of each call to Tr: the literals of its first argument, or of the second one in TrIn.</summary>
    private static IEnumerable<string> Said(string code)
    {
        Match[] all = [.. Token().Matches(code).Where(m => m.Groups["text"].Success || m.Groups["name"].Success || m.Groups["sign"].Success)];
        for (int i = 1; i + 1 < all.Length; i++)
        {
            string name = all[i].Value.Split("::")[^1];
            if (name is not ("Tr" or "TrIn") || all[i + 1].Value != "(" || all[i - 1].Value == "*") continue;
            int at = 0, want = name == "Tr" ? 0 : 1;
            var text = new StringBuilder();
            for (int j = i + 2, depth = 0; j < all.Length && at <= want; j++)
            {
                string v = all[j].Value;
                if (all[j].Groups["text"].Success) { if (at == want && depth == 0) text.Append(v); continue; }
                if (text.Length > 0) { yield return Plain(text.ToString()); text.Clear(); }
                if (v is "(" or "[" or "{") depth++;
                else if (v is ")" or "]" or "}" && depth-- == 0) break;
                else if (v == "," && depth == 0) at++;
            }
        }
    }

    [Fact]
    public void EachPhraseOfThePlugin_IsInPortuguese_AndNothingIsLeftOver()
    {
        Dictionary<string, string> words = [];
        foreach (Match m in Row().Matches(Read("NativeI18nPt.h"))) Assert.True(words.TryAdd(Plain(m.Groups["en"].Value), Plain(m.Groups["pt"].Value)), "twice: " + m.Value);
        Assert.Equal(Read("NativeI18nPt.h").Split('\n').Count(l => l.StartsWith("    {", StringComparison.Ordinal)), words.Count);

        HashSet<string> said = [.. new[] { "*.h", "*.cpp" }.SelectMany(p => Directory.GetFiles(Native, p)).Where(f => Path.GetFileName(f) is var n && !n.StartsWith("selfcheck", StringComparison.Ordinal) && !n.StartsWith("NativeI18n", StringComparison.Ordinal))
            .SelectMany(f => Said(File.ReadAllText(f)))];
        Assert.True(said.Count > 200, $"only {said.Count}");
        foreach (string file in new[] { "NametagOverlay.h", "PedCatalog.h" })
            foreach (Match m in Names().Matches(Read(file))) foreach (Match t in Token().Matches(m.Groups["in"].Value)) if (t.Groups["text"].Success) said.Add(Plain(t.Value));
        foreach (Match m in Clothes().Matches(Read("WardrobeCatalog.h"))) said.Add(Plain(m.Groups["en"].Value));

        string[] missing = [.. said.Where(s => !words.ContainsKey(s))], left = [.. words.Keys.Where(k => !said.Contains(k))];
        Assert.True(missing.Length == 0, "NativeI18nPt.h does not have:\n" + string.Join("\n", missing));
        Assert.True(left.Length == 0, "NativeI18nPt.h has what nobody says any more:\n" + string.Join("\n", left));
        Assert.All(words, w => Assert.True(PlacesOf(w.Key).SequenceEqual(PlacesOf(w.Value)), $"{w.Key} -> {w.Value}"));
        // Some are put together with what goes before or after.
        Assert.All(words, w => Assert.True(w.Key.StartsWith(' ') == w.Value.StartsWith(' ') && w.Key.EndsWith(' ') == w.Value.EndsWith(' '), $"[{w.Key}] -> [{w.Value}]"));
    }

    [Fact]
    public void ThePanel_SaysTheSame_InTheThreeLanguages()
    {
        string[] parts = Regex.Split(Read(Path.Combine("panel", "words.js")), @"^  (?:en|es|pt): \{$", RegexOptions.Multiline);
        Assert.Equal(4, parts.Length);
        (string Key, string Places)[][] all = [.. parts[1..].Select(p => Word().Matches(p).Select(m => m.Groups["order"].Success ? (m.Groups["order"].Value, "") : (m.Groups["key"].Value, string.Concat(PlacesOf(m.Groups["text"].Value).Order()))).ToArray())];
        Assert.True(all[0].Length > 120, $"only {all[0].Length}");
        Assert.Equal(all[0], all[1]);
        Assert.Equal(all[0], all[2]);
        Assert.Contains("['pt', 'Português']", Read(Path.Combine("panel", "app.js")));
    }
}
