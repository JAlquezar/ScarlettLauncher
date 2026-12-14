using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public static class TourGeometryMath
{
    public static Point ComputeCardPosition(Rect viewport, Rect spotlight, Size cardSize)
    {
        const double gap = 16;
        const double margin = 16;

        if (spotlight.IsEmpty || spotlight.Width <= 0 || spotlight.Height <= 0)
        {
            double cx = Math.Max(margin, (viewport.Width - cardSize.Width) / 2.0);
            double cy = Math.Max(margin, (viewport.Height - cardSize.Height) / 2.0);
            return new Point(cx, cy);
        }

        double x, y;
        if (spotlight.Right + gap + cardSize.Width + margin <= viewport.Width)
        {
            x = spotlight.Right + gap;
            y = spotlight.Top;
        }
        else if (spotlight.Bottom + gap + cardSize.Height + margin <= viewport.Height)
        {
            x = spotlight.Left;
            y = spotlight.Bottom + gap;
        }
        else if (spotlight.Top - gap - cardSize.Height >= margin)
        {
            x = spotlight.Left;
            y = spotlight.Top - gap - cardSize.Height;
        }
        else if (spotlight.Left - gap - cardSize.Width >= margin)
        {
            x = spotlight.Left - gap - cardSize.Width;
            y = spotlight.Top;
        }
        else
        {
            x = (viewport.Width - cardSize.Width) / 2.0;
            y = (viewport.Height - cardSize.Height) / 2.0;
        }

        x = Math.Clamp(x, margin, Math.Max(margin, viewport.Width - cardSize.Width - margin));
        y = Math.Clamp(y, margin, Math.Max(margin, viewport.Height - cardSize.Height - margin));
        return new Point(x, y);
    }
}

public partial class MainWindow
{
    private const int LauncherTourVersion = 1;

    private sealed record LauncherTourStep(
        string TitleKey,
        string BodyKey,
        Func<RadioButton?> NavSelector,
        Func<RadioButton?>? SubTabSelector,
        Func<FrameworkElement?> TargetSelector);

    private IReadOnlyList<LauncherTourStep>? _launcherTourSteps;
    private int _tourIndex;
    private bool _tourActive;

    private IReadOnlyList<LauncherTourStep> GetLauncherTourSteps() =>
        _launcherTourSteps ??=
        [
            new("str.tour.step1_title", "str.tour.step1_body", () => NavHome, null, () => BorderHeroBanner),
            new("str.tour.step2_title", "str.tour.step2_body", () => NavHome, null, () => ListSidebarPorts),
            new("str.tour.step3_title", "str.tour.step3_body", () => NavPorts, null, () => NavPorts),
            new("str.tour.step4_title", "str.tour.step4_body", () => NavOnline, null, () => NavOnline),
            new("str.tour.step5_title", "str.tour.step5_body", () => NavMods, null, () => NavMods),
            new("str.tour.step6_title", "str.tour.step6_body", () => NavPlay, null, () => NavPlay),
            new("str.tour.step7_title", "str.tour.step7_body", () => NavSettings, () => TabSettingsSystem, () => TabSettingsSystem),
            new("str.tour.step8_title", "str.tour.step8_body", () => NavSettings, () => TabSettingsGeneral, () => BtnReplayTour),
        ];

    private void OnReplayTour(object sender, RoutedEventArgs e) => StartLauncherTour();

    private void StartLauncherTour()
    {
        if (TourOverlay is null)
            return;

        _tourIndex = 0;
        _tourActive = true;
        TourOverlay.Visibility = Visibility.Visible;
        PreviewKeyDown -= OnLauncherTourPreviewKeyDown;
        PreviewKeyDown += OnLauncherTourPreviewKeyDown;
        ShowCurrentLauncherTourStep();
    }

    private void OnTourSkip(object sender, RoutedEventArgs e) => FinishLauncherTour();

    private void OnTourPrev(object sender, RoutedEventArgs e)
    {
        if (!_tourActive || _tourIndex <= 0)
            return;
        _tourIndex--;
        ShowCurrentLauncherTourStep();
    }

    private void OnTourNext(object sender, RoutedEventArgs e)
    {
        if (!_tourActive)
            return;

        IReadOnlyList<LauncherTourStep> steps = GetLauncherTourSteps();
        if (_tourIndex + 1 >= steps.Count)
        {
            FinishLauncherTour();
            return;
        }

        _tourIndex++;
        ShowCurrentLauncherTourStep();
    }

    private void OnLauncherSizeChanged(object sender, SizeChangedEventArgs e)
    {
        if (_tourActive)
            Dispatcher.BeginInvoke(PositionLauncherTourOverlay, DispatcherPriority.Loaded);
    }

    private void OnLauncherTourPreviewKeyDown(object sender, KeyEventArgs e)
    {
        if (!_tourActive)
            return;

        if (e.Key == Key.Escape)
        {
            e.Handled = true;
            FinishLauncherTour();
        }
        else if (e.Key is Key.Right or Key.Enter)
        {
            e.Handled = true;
            OnTourNext(sender, new RoutedEventArgs());
        }
        else if (e.Key == Key.Left)
        {
            e.Handled = true;
            OnTourPrev(sender, new RoutedEventArgs());
        }
    }

    private void RefreshLauncherTourLocalization()
    {
        if (_tourActive)
            ShowCurrentLauncherTourStep();
    }

    private void ShowCurrentLauncherTourStep()
    {
        IReadOnlyList<LauncherTourStep> steps = GetLauncherTourSteps();
        _tourIndex = Math.Clamp(_tourIndex, 0, steps.Count - 1);
        LauncherTourStep step = steps[_tourIndex];

        RadioButton? nav = step.NavSelector();
        if (nav is not null && nav.IsChecked != true)
            nav.IsChecked = true;

        RadioButton? sub = step.SubTabSelector?.Invoke();
        if (sub is not null && sub.IsChecked != true)
            sub.IsChecked = true;

        if (TxtTourStepBadge is not null)
            TxtTourStepBadge.Text = I18n.F("str.tour.step_fmt", _tourIndex + 1, steps.Count);
        if (TxtTourTitle is not null)
            TxtTourTitle.Text = I18n.T(step.TitleKey);
        if (TxtTourBody is not null)
            TxtTourBody.Text = I18n.T(step.BodyKey);
        if (BtnTourSkip is not null)
            BtnTourSkip.Content = I18n.T("str.tour.skip");
        if (BtnTourPrev is not null)
        {
            BtnTourPrev.Content = I18n.T("str.tour.prev");
            BtnTourPrev.Visibility = _tourIndex > 0 ? Visibility.Visible : Visibility.Collapsed;
        }
        if (BtnTourNext is not null)
            BtnTourNext.Content = I18n.T(_tourIndex + 1 >= steps.Count ? "str.tour.finish" : "str.tour.next");

        Dispatcher.BeginInvoke(PositionLauncherTourOverlay, DispatcherPriority.Loaded);
    }

    private void PositionLauncherTourOverlay()
    {
        if (!_tourActive || TourOverlay is null || TourBackdropPath is null || TourCard is null || TourSpotlightRing is null)
            return;

        double vw = TourOverlay.ActualWidth;
        double vh = TourOverlay.ActualHeight;
        if (vw < 40 || vh < 40)
            return;

        IReadOnlyList<LauncherTourStep> steps = GetLauncherTourSteps();
        FrameworkElement? target = steps[_tourIndex].TargetSelector();

        TourCard.Measure(new Size(378, double.PositiveInfinity));
        double cardW = TourCard.DesiredSize.Width > 10 ? TourCard.DesiredSize.Width : 378;
        double cardH = TourCard.DesiredSize.Height > 10 ? TourCard.DesiredSize.Height : 210;

        Rect fullViewport = new(0, 0, vw, vh);
        Rect spotlight = Rect.Empty;

        if (target is not null && target.IsVisible && target.ActualWidth >= 2 && target.ActualHeight >= 2)
        {
            try
            {
                Point topLeft = target.TransformToAncestor(TourOverlay).Transform(new Point(0, 0));
                const double pad = 7;
                double left = Math.Max(4, topLeft.X - pad);
                double top = Math.Max(4, topLeft.Y - pad);
                double width = Math.Min(vw - left - 4, target.ActualWidth + pad * 2);
                double height = Math.Min(vh - top - 4, target.ActualHeight + pad * 2);
                if (width > 4 && height > 4)
                    spotlight = new Rect(left, top, width, height);
            }
            catch { spotlight = Rect.Empty; }
        }

        if (spotlight.IsEmpty)
        {
            TourBackdropPath.Data = new RectangleGeometry(fullViewport);
            TourSpotlightRing.Visibility = Visibility.Collapsed;
        }
        else
        {
            var outer = new RectangleGeometry(fullViewport);
            var hole = new RectangleGeometry(spotlight, 10, 10);
            TourBackdropPath.Data = new CombinedGeometry(GeometryCombineMode.Exclude, outer, hole);

            TourSpotlightRing.Visibility = Visibility.Visible;
            TourSpotlightRing.Width = spotlight.Width;
            TourSpotlightRing.Height = spotlight.Height;
            Canvas.SetLeft(TourSpotlightRing, spotlight.Left);
            Canvas.SetTop(TourSpotlightRing, spotlight.Top);
        }

        Point cardPos = TourGeometryMath.ComputeCardPosition(fullViewport, spotlight, new Size(cardW, cardH));
        Canvas.SetLeft(TourCard, cardPos.X);
        Canvas.SetTop(TourCard, cardPos.Y);
    }

    private void FinishLauncherTour()
    {
        _tourActive = false;
        PreviewKeyDown -= OnLauncherTourPreviewKeyDown;
        if (TourOverlay is not null)
            TourOverlay.Visibility = Visibility.Collapsed;

        _config.OnboardingTourCompleted = true;
        _config.OnboardingTourVersion = LauncherTourVersion;
        ConfigStore.Save(_config);
    }
}
