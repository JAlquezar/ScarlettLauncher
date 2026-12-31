using System.Collections.Concurrent;
using System.IO;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace ScarlettLauncher.Services;

/// <summary>The icons that developers give to PortWatch, small and kept on disk. Without one there is no icon.</summary>
public static class PortIcons
{
    /// <summary>For a port whose developer shows no icon: its first letter, always on the same colour.</summary>
    public static ImageSource Letter(string id, string name)
    {
        int seed = id.Aggregate(17, (sum, c) => unchecked(sum * 31 + char.ToLowerInvariant(c)));
        double hue = (seed & 0x7FFFFFFF) % 360 / 60.0, x = 1 - Math.Abs(hue % 2 - 1);
        (double r, double g, double b) = (int)hue switch { 0 => (1d, x, 0d), 1 => (x, 1d, 0d), 2 => (0d, 1d, x), 3 => (0d, x, 1d), 4 => (x, 0d, 1d), _ => (1d, 0d, x) };
        static byte Tone(double part) => (byte)(44 + 58 * part);
        string letter = name.FirstOrDefault(char.IsLetterOrDigit) is var first && first != default ? char.ToUpperInvariant(first).ToString() : "?";
        var face = new Typeface(new FontFamily("Bahnschrift, Segoe UI"), FontStyles.Normal, FontWeights.SemiBold, FontStretches.Normal);
        var text = new FormattedText(letter, System.Globalization.CultureInfo.InvariantCulture, FlowDirection.LeftToRight, face, 34, Brushes.White, 1);
        var drawing = new DrawingGroup();
        using (DrawingContext to = drawing.Open())
        {
            to.DrawRectangle(new SolidColorBrush(Color.FromRgb(Tone(r), Tone(g), Tone(b))), null, new Rect(0, 0, 64, 64));
            to.DrawText(text, new Point((64 - text.Width) / 2, (64 - text.Height) / 2));
        }
        var image = new DrawingImage(drawing);
        image.Freeze();
        return image;
    }

    private const int LargestIcon = 3 * 1024 * 1024;
    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromSeconds(15), MaxResponseContentBufferSize = LargestIcon };
    private static readonly ConcurrentDictionary<string, Task<BitmapSource?>> Known = new(StringComparer.Ordinal);

    public static Task<BitmapSource?> GetAsync(string url) =>
        Uri.TryCreate(url, UriKind.Absolute, out Uri? address) && address.Scheme == Uri.UriSchemeHttps && RepoSource.IsPublicHost(address.Host)
            ? Known.GetOrAdd(url, u => Task.Run(() => LoadAsync(u)))
            : Task.FromResult<BitmapSource?>(null);

    private static async Task<BitmapSource?> LoadAsync(string url)
    {
        string file = Path.Combine(ConfigStore.Dir, "cache", "port-icons",
            Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(url)))[..24]);
        try
        {
            byte[] bytes;
            if (File.Exists(file))
            {
                bytes = await File.ReadAllBytesAsync(file);
            }
            else
            {
                bytes = await Http.GetByteArrayAsync(url);
                Directory.CreateDirectory(Path.GetDirectoryName(file)!);
                await File.WriteAllBytesAsync(file, bytes);
            }

            var image = new BitmapImage();
            image.BeginInit();
            image.CacheOption = BitmapCacheOption.OnLoad;
            image.DecodePixelWidth = 96;
            image.StreamSource = new MemoryStream(bytes);
            image.EndInit();
            image.Freeze();
            return image;
        }
        catch (Exception ex) when (ex is HttpRequestException or TaskCanceledException or IOException or UnauthorizedAccessException
            or NotSupportedException or ArgumentException or InvalidOperationException or System.Runtime.InteropServices.COMException)
        {
            // An icon in a format Windows cannot read (WebP without its codec) or that is gone is not worth a message.
            System.Diagnostics.Debug.WriteLine($"[scarlett] icon {url}: {ex.Message}");
            return null;
        }
    }
}
