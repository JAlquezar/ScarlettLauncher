using System.IO;
using System.Text;

namespace ScarlettLauncher.Services;

/// <summary>
/// The log of the launcher on disk. The one on the screen is cut when it gets long and is cleared whenever the game starts,
/// so a long session was exported without its beginning.
/// </summary>
public sealed class LauncherLogFile(string path, long mostBytes = 8L * 1024 * 1024)
{
    public string FilePath { get; } = path;
    public string OlderPath { get; } = Path.ChangeExtension(path, ".old.log");

    /// <summary>False when it could not be written. The launcher goes on without it.</summary>
    public bool Append(string text)
    {
        if (text.Length == 0) return true;
        try
        {
            if (Path.GetDirectoryName(FilePath) is { Length: > 0 } dir) Directory.CreateDirectory(dir);
            var current = new FileInfo(FilePath);
            if (current.Exists && current.Length > mostBytes) File.Move(FilePath, OlderPath, overwrite: true);
            // Shared: it is exported while the game runs, and there may be two launchers.
            using var file = new FileStream(FilePath, FileMode.Append, FileAccess.Write, FileShare.ReadWrite | FileShare.Delete);
            file.Write(Encoding.UTF8.GetBytes(DiagnosticLogExporter.ScrubTokens(text)));
            return true;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }
}
