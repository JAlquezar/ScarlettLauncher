using System.IO;
using System.Text;

namespace ScarlettLauncher.Services;

/// <summary>
/// Section-aware INI reader/writer that preserves all comments (<c>;</c> or <c>#</c>),
/// blank lines, unknown keys, and section order across <c>settings.ini</c>,
/// <c>controls.ini</c>, and <c>menyooConfig.ini</c>.
/// </summary>
public sealed class SectionedIni
{
    private readonly List<string> _lines;

    private SectionedIni(List<string> lines) => _lines = lines;

    public static SectionedIni Load(string path) =>
        File.Exists(path)
            ? new SectionedIni(File.ReadAllLines(path, Encoding.UTF8).ToList())
            : new SectionedIni(new List<string>());

    public string Get(string section, string key, string fallback = "")
    {
        string currentSection = string.Empty;
        foreach (string line in _lines)
        {
            string stripped = StripComment(line);
            if (TryParseSection(stripped, out string secName))
            {
                currentSection = secName;
                continue;
            }

            if (!currentSection.Equals(section, StringComparison.OrdinalIgnoreCase))
                continue;

            int eq = stripped.IndexOf('=');
            if (eq > 0 && stripped[..eq].Trim().Equals(key, StringComparison.OrdinalIgnoreCase))
                return stripped[(eq + 1)..].Trim();
        }

        return fallback;
    }

    public void Set(string section, string key, string value)
    {
        string currentSection = string.Empty;
        int sectionEndLine = -1;
        bool sectionFound = string.IsNullOrEmpty(section);

        for (int i = 0; i < _lines.Count; i++)
        {
            string stripped = StripComment(_lines[i]);
            if (TryParseSection(stripped, out string secName))
            {
                if (sectionFound && currentSection.Equals(section, StringComparison.OrdinalIgnoreCase))
                    sectionEndLine = i;

                currentSection = secName;
                if (currentSection.Equals(section, StringComparison.OrdinalIgnoreCase))
                    sectionFound = true;
                continue;
            }

            if (!currentSection.Equals(section, StringComparison.OrdinalIgnoreCase))
                continue;

            if (stripped.Length > 0)
                sectionEndLine = i + 1;

            int eq = stripped.IndexOf('=');
            if (eq > 0 && stripped[..eq].Trim().Equals(key, StringComparison.OrdinalIgnoreCase))
            {
                _lines[i] = $"{key} = {value}";
                return;
            }
        }

        if (!sectionFound)
        {
            if (_lines.Count > 0 && !string.IsNullOrWhiteSpace(_lines[^1]))
                _lines.Add(string.Empty);
            _lines.Add($"[{section}]");
            _lines.Add($"{key} = {value}");
            return;
        }

        if (sectionEndLine >= 0 && sectionEndLine <= _lines.Count)
            _lines.Insert(sectionEndLine, $"{key} = {value}");
        else
            _lines.Add($"{key} = {value}");
    }

    public void Save(string path)
    {
        string? dir = Path.GetDirectoryName(path);
        if (!string.IsNullOrEmpty(dir))
            Directory.CreateDirectory(dir);

        File.WriteAllLines(path, _lines, new UTF8Encoding(false));
    }

    private static string StripComment(string line)
    {
        int cut = line.IndexOfAny([';', '#']);
        return (cut >= 0 ? line[..cut] : line).Trim();
    }

    private static bool TryParseSection(string stripped, out string sectionName)
    {
        if (stripped.Length >= 2 && stripped[0] == '[' && stripped[^1] == ']')
        {
            sectionName = stripped[1..^1].Trim();
            return true;
        }

        sectionName = string.Empty;
        return false;
    }
}
