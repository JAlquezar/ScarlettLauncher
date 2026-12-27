using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace ScarlettLauncher.Services;

public sealed record AccentPreset(string Id, string Label, string Hex, string DarkHex);

/// <summary>
/// Manages dynamic runtime accent colors, backdrop opacity, and safe custom backdrop loading.
/// </summary>
public static class ThemeService
{
    public static readonly IReadOnlyList<AccentPreset> Presets =
    [
        new("scarlet", "Scarlet Red", "#E23B4E", "#8E1F2C"),
        new("sunset", "Vice Sunset", "#FF5E8E", "#9C244A"),
        new("cyan", "Neon Cyan", "#00B8D9", "#0B5E73"),
        new("emerald", "Emerald", "#2ECC71", "#186E3E"),
        new("amber", "Amber Gold", "#F59E0B", "#8F5704"),
    ];

    public static void ApplyAccent(string? accentHex)
    {
        if (Application.Current?.Resources is null)
            return;

        AccentPreset matched = Presets.FirstOrDefault(p =>
            p.Hex.Equals((accentHex ?? "").Trim(), StringComparison.OrdinalIgnoreCase))
            ?? Presets[0];

        Color primary = ParseColor(matched.Hex, Color.FromRgb(0xE2, 0x3B, 0x4E));
        Color dark = ParseColor(matched.DarkHex, Color.FromRgb(0x8E, 0x1F, 0x2C));
        Color glowLight = Color.FromRgb(
            (byte)Math.Min(255, primary.R + 12),
            (byte)Math.Min(255, primary.G + 12),
            (byte)Math.Min(255, primary.B + 12));

        Application.Current.Resources["Scarlet"] = new SolidColorBrush(primary);
        Application.Current.Resources["ScarletDark"] = new SolidColorBrush(dark);
        Application.Current.Resources["ScarletGlow"] = new LinearGradientBrush(glowLight, dark, 45);
        Application.Current.Resources["ScarletTint"] = new SolidColorBrush(Color.FromArgb(0x36, primary.R, primary.G, primary.B));
        Application.Current.Resources["ScarletBorder"] = new SolidColorBrush(Color.FromArgb(0x7A, primary.R, primary.G, primary.B));
    }

    public static ImageSource LoadBackdropImage(string? customPath)
    {
        if (!string.IsNullOrWhiteSpace(customPath) && File.Exists(customPath))
        {
            try
            {
                var custom = new BitmapImage();
                custom.BeginInit();
                custom.UriSource = new Uri(Path.GetFullPath(customPath), UriKind.Absolute);
                custom.CacheOption = BitmapCacheOption.OnLoad;
                custom.EndInit();
                return custom;
            }
            catch
            {
                // Fall back to built-in backdrop on unreadable image files.
            }
        }

        return new BitmapImage(new Uri("pack://application:,,,/ScarlettLauncher;component/assets/backdrop.jpg", UriKind.Absolute));
    }

    private static Color ParseColor(string hex, Color fallback)
    {
        try
        {
            return (Color)ColorConverter.ConvertFromString(hex);
        }
        catch
        {
            return fallback;
        }
    }
}
