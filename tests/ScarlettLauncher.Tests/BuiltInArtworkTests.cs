using System.Threading;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>The pictures inside the program: a wrong name only shows when the window opens.</summary>
public sealed class BuiltInArtworkTests
{
    [Fact]
    public void BuiltInPicturesLoadFromTheProgram()
    {
        OnStaThread(() =>
        {
            _ = Application.Current; // Touching the class registers "pack:", even when no window was opened.
            var config = new AppConfig();

            AssertSize(ThemeService.LoadBackdropImage(""), 2400, 1350);
            AssertSize(PortCoverService.LoadPortHero(config, "larpcity-nvidia"), 1600, 640);
            AssertSize(PortCoverService.LoadPortPoster(config, "larpcity-nvidia"), 600, 900);
            AssertSize(PortCoverService.LoadPortThumb(config, "larpcity-nvidia"), 96, 144);
        });
    }

    private static void AssertSize(ImageSource image, int width, int height)
    {
        var bitmap = Assert.IsAssignableFrom<BitmapSource>(image);
        Assert.Equal((width, height), (bitmap.PixelWidth, bitmap.PixelHeight));
    }

    private static void OnStaThread(Action action)
    {
        Exception? failure = null;
        var thread = new Thread(() =>
        {
            try { action(); }
            catch (Exception ex) { failure = ex; }
        });
        thread.SetApartmentState(ApartmentState.STA);
        thread.Start();
        thread.Join();
        if (failure is not null)
            throw new InvalidOperationException("The built-in pictures did not load", failure);
    }
}
