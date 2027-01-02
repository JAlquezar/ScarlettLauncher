using System.Runtime.CompilerServices;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using ScarlettLauncher.Services;

namespace ScarlettLauncher.Views;

/// <summary>The photographs of assets/places: whole for the page, and small for the rows of the list. Each one is read the first time that it is shown.</summary>
public static class PlacePhotos
{
    public static readonly string[] Names = ["bay", "causeway", "cypress", "keys", "marina", "marsh", "oceandrive", "tower"];

    private static readonly ServerPlaces Places = new(Names.Length);
    private static readonly Dictionary<int, ImageSource> Small = [];
    private static readonly ConditionalWeakTable<ImageSource, ImageSource> Grey = [];
    private static (int At, ImageSource Photo)? _whole;

    public static void Settle(IEnumerable<string> ids) => Places.Settle(ids);

    public static ImageSource SmallOf(string id)
    {
        int at = Places.Of(id);
        return Small.TryGetValue(at, out ImageSource? photo) ? photo : Small[at] = Read(at, 240);
    }

    /// <summary>Only the last one is kept whole: each takes 8 MB of memory.</summary>
    public static ImageSource WholeOf(string id)
    {
        int at = Places.Of(id);
        if (_whole is not { } last || last.At != at) _whole = last = (at, Read(at, 0));
        return last.Photo;
    }

    /// <summary>The same photograph without colour, for a server that does not answer.</summary>
    public static ImageSource GreyOf(ImageSource photo) => Grey.GetValue(photo, static colour =>
    {
        if (colour is not BitmapSource bitmap) return colour;
        var made = new FormatConvertedBitmap(bitmap, PixelFormats.Gray8, null, 0);
        made.Freeze();
        return made;
    });

    private static BitmapImage Read(int at, int width)
    {
        var photo = new BitmapImage();
        photo.BeginInit();
        photo.CacheOption = BitmapCacheOption.OnLoad;
        if (width > 0) photo.DecodePixelWidth = width;
        photo.UriSource = new Uri($"pack://application:,,,/ScarlettLauncher;component/assets/places/{Names[at]}.jpg");
        photo.EndInit();
        photo.Freeze();
        return photo;
    }
}
