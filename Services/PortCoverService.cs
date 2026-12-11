using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using Microsoft.Win32;

namespace ScarlettLauncher.Services;

/// <summary>
/// Resolves, copies, caches, and resets per-port and global default cover artwork
/// without locking source images on disk.
/// </summary>
public static class PortCoverService
{
    public static string CoversDir => Path.Combine(ConfigStore.Dir, "covers");

    private static readonly string DefaultPosterPackUri =
        "pack://application:,,,/ScarlettLauncher;component/assets/port-cover-default.png";
    private static readonly string DefaultHeroPackUri =
        "pack://application:,,,/ScarlettLauncher;component/assets/port-hero-default.png";

    public static bool HasCustomPortCover(AppConfig config, string runnerId) =>
        !string.IsNullOrWhiteSpace(runnerId)
        && config.PortCoverPaths.TryGetValue(runnerId, out string? path)
        && !string.IsNullOrWhiteSpace(path)
        && File.Exists(path);

    public static bool HasCustomDefaultCover(AppConfig config) =>
        !string.IsNullOrWhiteSpace(config.DefaultPortCoverPath)
        && File.Exists(config.DefaultPortCoverPath);

    public static string? ResolveCoverFilePath(AppConfig config, string runnerId)
    {
        if (!string.IsNullOrWhiteSpace(runnerId)
            && config.PortCoverPaths.TryGetValue(runnerId, out string? portPath)
            && !string.IsNullOrWhiteSpace(portPath)
            && File.Exists(portPath))
        {
            return portPath;
        }

        if (!string.IsNullOrWhiteSpace(config.DefaultPortCoverPath) && File.Exists(config.DefaultPortCoverPath))
            return config.DefaultPortCoverPath;

        return null;
    }

    public static ImageSource LoadPortPoster(AppConfig config, string runnerId) =>
        LoadImageOrFallback(ResolveCoverFilePath(config, runnerId), DefaultPosterPackUri, decodeWidth: 600);

    public static ImageSource LoadPortHero(AppConfig config, string runnerId) =>
        LoadImageOrFallback(ResolveCoverFilePath(config, runnerId), DefaultHeroPackUri, decodeWidth: 1600);

    public static ImageSource LoadPortThumb(AppConfig config, string runnerId) =>
        LoadImageOrFallback(ResolveCoverFilePath(config, runnerId), DefaultPosterPackUri, decodeWidth: 96);

    public static string SavePortCover(
        AppConfig config,
        string runnerId,
        string sourceFilePath,
        string? coversDirOverride = null,
        bool persistConfig = true)
    {
        string targetDir = string.IsNullOrWhiteSpace(coversDirOverride) ? CoversDir : coversDirOverride;
        string prefix = $"port_{SanitizeId(runnerId)}_";
        string copied = CopyIntoCoversDir(targetDir, prefix, sourceFilePath);
        config.PortCoverPaths[runnerId] = copied;
        if (persistConfig)
            ConfigStore.Save(config);
        return copied;
    }

    public static void ResetPortCover(
        AppConfig config,
        string runnerId,
        string? coversDirOverride = null,
        bool persistConfig = true)
    {
        string targetDir = string.IsNullOrWhiteSpace(coversDirOverride) ? CoversDir : coversDirOverride;
        config.PortCoverPaths.Remove(runnerId);
        DeleteMatchingBestEffort(targetDir, $"port_{SanitizeId(runnerId)}_*");
        if (persistConfig)
            ConfigStore.Save(config);
    }

    public static string SaveDefaultCover(
        AppConfig config,
        string sourceFilePath,
        string? coversDirOverride = null,
        bool persistConfig = true)
    {
        string targetDir = string.IsNullOrWhiteSpace(coversDirOverride) ? CoversDir : coversDirOverride;
        string copied = CopyIntoCoversDir(targetDir, "default_", sourceFilePath);
        config.DefaultPortCoverPath = copied;
        if (persistConfig)
            ConfigStore.Save(config);
        return copied;
    }

    public static void ResetDefaultCover(
        AppConfig config,
        string? coversDirOverride = null,
        bool persistConfig = true)
    {
        string targetDir = string.IsNullOrWhiteSpace(coversDirOverride) ? CoversDir : coversDirOverride;
        config.DefaultPortCoverPath = "";
        DeleteMatchingBestEffort(targetDir, "default_*");
        if (persistConfig)
            ConfigStore.Save(config);
    }

    public static string? PickImageFile(Window owner, string title)
    {
        var dlg = new OpenFileDialog
        {
            Title = title,
            Filter = "Images|*.png;*.jpg;*.jpeg;*.webp;*.bmp",
        };
        return dlg.ShowDialog(owner) == true && File.Exists(dlg.FileName) ? dlg.FileName : null;
    }

    private static ImageSource LoadImageOrFallback(string? filePath, string fallbackPackUri, int decodeWidth)
    {
        if (!string.IsNullOrWhiteSpace(filePath) && File.Exists(filePath))
        {
            try
            {
                var bmp = new BitmapImage();
                bmp.BeginInit();
                bmp.UriSource = new Uri(Path.GetFullPath(filePath), UriKind.Absolute);
                bmp.CacheOption = BitmapCacheOption.OnLoad;
                if (decodeWidth > 0)
                    bmp.DecodePixelWidth = decodeWidth;
                bmp.EndInit();
                bmp.Freeze();
                return bmp;
            }
            catch
            {
                // Corrupt or unsupported local image falls back to the built-in default asset.
            }
        }

        var fallback = new BitmapImage();
        fallback.BeginInit();
        fallback.UriSource = new Uri(fallbackPackUri, UriKind.Absolute);
        fallback.CacheOption = BitmapCacheOption.OnLoad;
        if (decodeWidth > 0 && decodeWidth <= 160)
            fallback.DecodePixelWidth = decodeWidth;
        fallback.EndInit();
        fallback.Freeze();
        return fallback;
    }

    private static string CopyIntoCoversDir(string targetDir, string prefix, string sourceFilePath)
    {
        if (!File.Exists(sourceFilePath))
            throw new FileNotFoundException("Cover image file not found.", sourceFilePath);

        Directory.CreateDirectory(targetDir);
        DeleteMatchingBestEffort(targetDir, $"{prefix}*");

        string ext = Path.GetExtension(sourceFilePath);
        if (string.IsNullOrWhiteSpace(ext))
            ext = ".png";

        string destPath = Path.Combine(targetDir, $"{prefix}{DateTimeOffset.UtcNow.ToUnixTimeMilliseconds()}{ext.ToLowerInvariant()}");
        File.Copy(sourceFilePath, destPath, overwrite: true);
        return destPath;
    }

    private static void DeleteMatchingBestEffort(string dir, string pattern)
    {
        if (!Directory.Exists(dir))
            return;

        foreach (string file in Directory.EnumerateFiles(dir, pattern))
        {
            try { File.Delete(file); } catch { /* Best-effort cleanup; ignore locked files. */ }
        }
    }

    private static string SanitizeId(string runnerId)
    {
        if (string.IsNullOrWhiteSpace(runnerId))
            return "unknown";
        char[] invalid = Path.GetInvalidFileNameChars();
        return new string(runnerId.Select(c => invalid.Contains(c) || c == '_' || c == ' ' ? '-' : char.ToLowerInvariant(c)).ToArray());
    }
}
