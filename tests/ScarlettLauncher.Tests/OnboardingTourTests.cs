using System.IO;
using System.Text;
using System.Text.Json;
using System.Windows;
using ScarlettLauncher;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

[Collection("I18n")] // the active language is global
public sealed class OnboardingTourTests
{
    [Fact]
    public void AppConfig_RoundTrips_TourCompletionAndVersion()
    {
        var cfg = new AppConfig
        {
            OnboardingTourCompleted = true,
            OnboardingTourVersion = 2,
        };

        string json = JsonSerializer.Serialize(cfg);
        AppConfig? parsed = JsonSerializer.Deserialize<AppConfig>(json);

        Assert.NotNull(parsed);
        Assert.True(parsed!.OnboardingTourCompleted);
        Assert.Equal(2, parsed.OnboardingTourVersion);
    }

    [Fact]
    public void TourGeometryMath_ComputesClampedOrCenteredCardPositions()
    {
        var viewport = new Rect(0, 0, 1280, 820);
        var card = new Size(378, 220);

        // Empty spotlight -> centered
        Point centered = TourGeometryMath.ComputeCardPosition(viewport, Rect.Empty, card);
        Assert.InRange(centered.X, 400, 500);
        Assert.InRange(centered.Y, 250, 350);

        // Spotlight near left -> card placed to the right
        Point right = TourGeometryMath.ComputeCardPosition(viewport, new Rect(20, 100, 220, 48), card);
        Assert.True(right.X >= 250);
        Assert.InRange(right.X + card.Width, 0, viewport.Width - 15);

        // Spotlight near bottom-right corner -> card never overflows viewport
        Point corner = TourGeometryMath.ComputeCardPosition(viewport, new Rect(1000, 700, 260, 100), card);
        Assert.True(corner.X >= 16);
        Assert.True(corner.Y >= 16);
        Assert.True(corner.X + card.Width <= viewport.Width - 15);
        Assert.True(corner.Y + card.Height <= viewport.Height - 15);
    }

    [Fact]
    public void I18n_PartialDiskLocale_MergesWithEmbeddedTourKeys()
    {
        string tempDir = Path.Combine(Path.GetTempPath(), $"scarlett-lnch-i18n-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tempDir);

        try
        {
            File.WriteAllText(
                Path.Combine(tempDir, "es.json"),
                """
                {
                  "_meta": { "code": "es", "name": "Spanish", "nativeName": "Español", "authors": "OldDisk" },
                  "strings": {
                    "str.status.ready": "Listo custom"
                  }
                }
                """,
                Encoding.UTF8);

            I18n.Apply("es", tempDir);

            Assert.Equal("Listo custom", I18n.T("str.status.ready"));
            Assert.NotEqual("str.tour.step1_title", I18n.T("str.tour.step1_title"));
            Assert.NotEqual("str.tour.skip", I18n.T("str.tour.skip"));
        }
        finally
        {
            I18n.Apply("es");
            try { Directory.Delete(tempDir, recursive: true); } catch { }
        }
    }
}
