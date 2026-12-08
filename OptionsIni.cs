using System.IO;
using System.Text;

namespace ScarlettLauncher;

/// <summary>
/// Reads and writes the runner's <c>options.ini</c> without losing the comments the package ships with.
/// The format is <c>key = value</c>, with <c>;</c> or <c>#</c> starting a comment.
/// </summary>
public sealed class OptionsIni
{
    private readonly List<string> _lines;

    private OptionsIni(List<string> lines) => _lines = lines;

    public static OptionsIni Load(string path)
    {
        if (!File.Exists(path))
            return new OptionsIni(new List<string>());

        return new OptionsIni(File.ReadAllLines(path, Encoding.UTF8).ToList());
    }

    public string Get(string key, string fallback = "")
    {
        foreach (string line in _lines)
        {
            string text = Strip(line);
            int equals = text.IndexOf('=');
            if (equals <= 0)
                continue;

            if (text[..equals].Trim().Equals(key, StringComparison.OrdinalIgnoreCase))
                return text[(equals + 1)..].Trim();
        }

        return fallback;
    }

    public void Set(string key, string value)
    {
        for (int i = 0; i < _lines.Count; i++)
        {
            string text = Strip(_lines[i]);
            int equals = text.IndexOf('=');
            if (equals <= 0 || !text[..equals].Trim().Equals(key, StringComparison.OrdinalIgnoreCase))
                continue;

            _lines[i] = $"{key} = {value}";
            return;
        }

        _lines.Add($"{key} = {value}");
    }

    public void Save(string path)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllLines(path, _lines, new UTF8Encoding(false));
    }

    private static string Strip(string line)
    {
        int cut = line.IndexOfAny(new[] { ';', '#' });
        return (cut >= 0 ? line[..cut] : line).Trim();
    }
}

public static class GameLocator
{
    public const string ExeName = "game_scarlett_master.exe";

    /// <summary>
    /// Cheap candidates only: the saved folder, folders around the launcher, and "GTA 6"-style folders on
    /// fixed drives. A full disk scan on every start would be worse than asking the player once.
    /// </summary>
    public static IEnumerable<string> Candidates(AppConfig config)
    {
        if (IsGameDir(config.GameDir))
            yield return config.GameDir;

        string? exeDir = Path.GetDirectoryName(Environment.ProcessPath);
        if (exeDir is not null)
        {
            for (var dir = new DirectoryInfo(exeDir); dir is not null; dir = dir.Parent)
            {
                if (IsGameDir(dir.FullName))
                    yield return dir.FullName;

                foreach (var child in SafeDirs(dir.FullName))
                {
                    if (IsGameDir(child))
                        yield return child;
                }
            }
        }

        foreach (var drive in DriveInfo.GetDrives().Where(d => d.DriveType == DriveType.Fixed && d.IsReady))
        {
            foreach (var child in SafeDirs(drive.RootDirectory.FullName))
            {
                if (IsGameDir(child))
                    yield return child;

                if (!child.Contains("GTA", StringComparison.OrdinalIgnoreCase))
                    continue;

                foreach (var grandChild in SafeDirs(child))
                    if (IsGameDir(grandChild))
                        yield return grandChild;
            }
        }
    }

    public static bool IsGameDir(string? dir) =>
        !string.IsNullOrWhiteSpace(dir) && File.Exists(Path.Combine(dir, ExeName));

    private static IEnumerable<string> SafeDirs(string path)
    {
        try
        {
            return Directory.EnumerateDirectories(path);
        }
        catch
        {
            return Array.Empty<string>();
        }
    }
}
