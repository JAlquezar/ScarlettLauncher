using System.Windows;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher.Views;

/// <summary>Paints the city of a server. See <see cref="CityPlan"/>.</summary>
public sealed class CityView : FrameworkElement
{
    private sealed record Sky(Color Top, Color Middle, Color Low, Color Sun, Color Far, Color Near);

    private static readonly Sky[] Evenings =
    [
        new(Hex(0x1B1436), Hex(0x74295C), Hex(0xF2785C), Hex(0xFFD9A3), Hex(0x6B2A56), Hex(0x1D1230)),
        new(Hex(0x22113C), Hex(0x8C2B6C), Hex(0xFF8490), Hex(0xFFE3C2), Hex(0x7A2C66), Hex(0x210F32)),
        new(Hex(0x06182B), Hex(0x0E4658), Hex(0x3FA999), Hex(0xEAF6CC), Hex(0x155664), Hex(0x071D2C)),
        new(Hex(0x110B2D), Hex(0x3C2B7C), Hex(0xAA60C8), Hex(0xFFCDE6), Hex(0x45307F), Hex(0x140D30)),
        new(Hex(0x1B141F), Hex(0x612B30), Hex(0xDE853E), Hex(0xFFE4A8), Hex(0x6A3230), Hex(0x1E131B)),
        new(Hex(0x060A1B), Hex(0x10244C), Hex(0x33639C), Hex(0xEAF2FF), Hex(0x1A3564), Hex(0x080F22)),
        new(Hex(0x0F1A32), Hex(0x3A4F7B), Hex(0xEBA661), Hex(0xFFF1C8), Hex(0x3B4A6E), Hex(0x101A2F)),
    ];
    private static readonly Sky Nobody = new(Hex(0x0C0F15), Hex(0x151A23), Hex(0x272E3A), Hex(0x3A4352), Hex(0x1C222D), Hex(0x0F131A));
    private static readonly Color[] Lights = [Hex(0xFFDF9B), Hex(0xFF9CC2), Hex(0x9BE4FF)];

    public static readonly DependencyProperty SeedProperty = Property(nameof(Seed), "");
    public static readonly DependencyProperty PlayersProperty = Property(nameof(Players), 0);
    public static readonly DependencyProperty CapacityProperty = Property(nameof(Capacity), 0);
    public static readonly DependencyProperty IsDarkProperty = Property(nameof(IsDark), false);
    public static readonly DependencyProperty IsStageProperty = Property(nameof(IsStage), false);
    public static readonly DependencyProperty RadiusProperty = Property(nameof(Radius), 0.0);
    public static readonly DependencyProperty GlowProperty = Property(nameof(Glow), 1.0);

    private CityPlan? _plan;
    private Drawing? _still;
    private (string, double, double, int, bool, bool) _made;

    public string Seed { get => (string)GetValue(SeedProperty); set => SetValue(SeedProperty, value); }
    public int Players { get => (int)GetValue(PlayersProperty); set => SetValue(PlayersProperty, value); }
    public int Capacity { get => (int)GetValue(CapacityProperty); set => SetValue(CapacityProperty, value); }
    /// <summary>The server does not answer.</summary>
    public bool IsDark { get => (bool)GetValue(IsDarkProperty); set => SetValue(IsDarkProperty, value); }
    public bool IsStage { get => (bool)GetValue(IsStageProperty); set => SetValue(IsStageProperty, value); }
    public double Radius { get => (double)GetValue(RadiusProperty); set => SetValue(RadiusProperty, value); }
    /// <summary>How many of the lights are on already, from 0 to 1.</summary>
    public double Glow { get => (double)GetValue(GlowProperty); set => SetValue(GlowProperty, value); }

    public bool OneWindowEach => _plan?.OneEach == true;

    private static DependencyProperty Property<T>(string name, T first) =>
        DependencyProperty.Register(name, typeof(T), typeof(CityView), new FrameworkPropertyMetadata(first, FrameworkPropertyMetadataOptions.AffectsRender));

    private static Color Hex(int rgb) => Color.FromRgb((byte)(rgb >> 16), (byte)(rgb >> 8), (byte)rgb);

    private static Color Fade(Color color, double opacity) => Color.FromArgb((byte)(opacity * 255), color.R, color.G, color.B);

    private static SolidColorBrush Plain(Color color)
    {
        var brush = new SolidColorBrush(color);
        brush.Freeze();
        return brush;
    }

    protected override void OnRender(DrawingContext dc)
    {
        double width = Math.Round(ActualWidth), height = Math.Round(ActualHeight);
        if (width < 8 || height < 8) return;
        var wanted = (Seed ?? "", width, height, Capacity, IsStage, IsDark);
        if (_plan is null || _made != wanted)
        {
            _plan = CityPlan.Of(wanted.Item1, width, height, Capacity, IsStage);
            _still = Still(_plan, IsDark ? Nobody : Evenings[_plan.Sky], width, height, IsStage, IsDark);
            _made = wanted;
        }
        var frame = new RectangleGeometry(new Rect(0, 0, width, height), Radius, Radius);
        frame.Freeze();
        dc.PushClip(frame);
        dc.DrawDrawing(_still);
        if (!IsDark) PaintLights(dc, _plan, (int)Math.Ceiling(_plan.Lit(Players) * Math.Clamp(Glow, 0, 1)), height);
        dc.Pop();
    }

    private static void PaintLights(DrawingContext dc, CityPlan plan, int on, double height)
    {
        Brush[] core = [.. Lights.Select(Plain)], halo = [.. Lights.Select(Halo)], water = [.. Lights.Select(c => (Brush)Plain(Fade(c, 0.26)))];
        for (int i = 0; i < on; i++)
        {
            CityWindow w = plan.Windows[i];
            dc.DrawEllipse(halo[w.Tint], null, new Point(w.X + w.Width / 2, w.Y + w.Height / 2), w.Width * 2.1, w.Height * 2);
            dc.DrawRectangle(core[w.Tint], null, new Rect(w.X, w.Y, w.Width, w.Height));
            double down = plan.Horizon + 2 + (plan.Horizon - w.Y) * 0.3;
            if (down < height) dc.DrawRectangle(water[w.Tint], null, new Rect(w.X, down, w.Width, Math.Min(height - down, w.Height * 2.2)));
        }
    }

    private static Brush Halo(Color light)
    {
        var halo = new RadialGradientBrush([new(Fade(light, 0.42), 0), new(Fade(light, 0.13), 0.5), new(Fade(light, 0), 1)]);
        halo.Freeze();
        return halo;
    }

    private static Drawing Still(CityPlan plan, Sky sky, double width, double height, bool stage, bool dark)
    {
        var all = new DrawingGroup();
        using (DrawingContext dc = all.Open())
        {
            var air = new LinearGradientBrush([new(sky.Top, 0), new(sky.Middle, 0.52), new(sky.Low, 1)], new Point(0, 0), new Point(0, 1));
            dc.DrawRectangle(air, null, new Rect(0, 0, width, plan.Horizon));
            if (!dark) PaintSun(dc, plan, sky);
            PaintClouds(dc, plan, sky, width);

            // What is far takes the colour of the air.
            var far = new LinearGradientBrush(Fade(sky.Far, 0.85), Fade(sky.Low, 0.5), 90);
            foreach (CityTower tower in plan.Far) dc.DrawGeometry(far, null, Shape(tower, plan.Horizon));
            Brush near = Plain(sky.Near), edge = Plain(Fade(sky.Low, 0.16)), off = Plain(Fade(sky.Low, 0.1)), beacon = Plain(Hex(0xFF4D5E));
            foreach (CityTower tower in plan.Near)
            {
                dc.DrawGeometry(near, null, Shape(tower, plan.Horizon));
                dc.DrawRectangle(edge, null, new Rect(tower.X, tower.Top + (tower.Roof == 3 ? tower.Width * 0.3 : 0), 1, Math.Max(0, tower.Height - tower.Width * 0.3)));
                if (tower.Roof == 2 && stage && !dark) dc.DrawEllipse(beacon, null, new Point(tower.X + tower.Width / 2, tower.Top - tower.Width * 0.5), 1.4, 1.4);
            }
            foreach (CityWindow w in plan.Windows) dc.DrawRectangle(off, null, new Rect(w.X, w.Y, w.Width, w.Height));
            PaintWater(dc, plan, sky, width, height, dark);
            if (stage) PaintPalms(dc, sky, width, height);
        }
        all.Freeze();
        return all;
    }

    private static void PaintSun(DrawingContext dc, CityPlan plan, Sky sky)
    {
        var centre = new Point(plan.SunX, plan.SunY);
        var glow = new RadialGradientBrush([new(Fade(sky.Sun, 0.5), 0), new(Fade(sky.Low, 0.24), 0.4), new(Fade(sky.Low, 0), 1)]);
        dc.DrawEllipse(glow, null, centre, plan.SunRadius * 4, plan.SunRadius * 4);
        dc.DrawEllipse(new LinearGradientBrush(sky.Sun, Fade(sky.Low, 0.95), 90), null, centre, plan.SunRadius, plan.SunRadius);
    }

    private static void PaintClouds(DrawingContext dc, CityPlan plan, Sky sky, double width)
    {
        for (int i = 0; i < 5; i++)
        {
            double y = plan.Horizon * (0.3 + 0.09 * i), x = width * (0.12 + 0.21 * ((i * 3 + plan.Sky) % 5)), wide = width * (0.13 + 0.03 * (i % 3));
            var mist = new LinearGradientBrush([new(Fade(sky.Low, 0), 0), new(Fade(sky.Low, 0.3), 0.5), new(Fade(sky.Low, 0), 1)], new Point(0, 0), new Point(1, 0));
            dc.DrawEllipse(mist, null, new Point(x, y), wide, Math.Max(1, plan.Horizon * 0.008));
        }
    }

    private static void PaintWater(DrawingContext dc, CityPlan plan, Sky sky, double width, double height, bool dark)
    {
        var sea = new LinearGradientBrush(Mix(sky.Near, sky.Low, dark ? 0.1 : 0.34), sky.Near, 90);
        dc.DrawRectangle(sea, null, new Rect(0, plan.Horizon, width, height - plan.Horizon));
        dc.DrawRectangle(Plain(Fade(sky.Low, 0.35)), null, new Rect(0, plan.Horizon, width, 1));
        if (dark) return;
        Brush shine = Plain(Fade(sky.Sun, 0.3));
        for (int i = 0; i < 6; i++)
        {
            double y = plan.Horizon + 3 + i * (height - plan.Horizon) / 6.5, wide = plan.SunRadius * (1.5 - 0.17 * i) * (i % 2 == 0 ? 1 : 0.66);
            dc.DrawRoundedRectangle(shine, null, new Rect(plan.SunX - wide / 2 + (i % 3 - 1) * 4, y, wide, 1.4), 0.7, 0.7);
        }
    }

    private static Color Mix(Color a, Color b, double share) =>
        Color.FromRgb((byte)(a.R + (b.R - a.R) * share), (byte)(a.G + (b.G - a.G) * share), (byte)(a.B + (b.B - a.B) * share));

    private static Geometry Shape(CityTower t, double horizon)
    {
        var shape = new StreamGeometry();
        using (StreamGeometryContext to = shape.Open())
        {
            double left = t.X, right = t.X + t.Width, middle = t.X + t.Width / 2, top = t.Top;
            to.BeginFigure(new Point(left, horizon), true, true);
            switch (t.Roof)
            {
                case 1:
                    double inset = t.Width * 0.22, step = t.Width * 0.28;
                    to.PolyLineTo([new(left, top), new(left + inset, top), new(left + inset, top - step), new(right - inset, top - step), new(right - inset, top), new(right, top)], false, false);
                    break;
                case 2:
                    to.PolyLineTo([new(left, top), new(middle - 1, top), new(middle - 0.5, top - t.Width * 0.5), new(middle + 0.5, top - t.Width * 0.5), new(middle + 1, top), new(right, top)], false, false);
                    break;
                case 3:
                    to.PolyLineTo([new(left, top + t.Width * 0.3), new(right, top)], false, false);
                    break;
                default:
                    to.PolyLineTo([new(left, top), new(right, top)], false, false);
                    break;
            }
            to.LineTo(new Point(right, horizon), false, false);
        }
        shape.Freeze();
        return shape;
    }

    private static void PaintPalms(DrawingContext dc, Sky sky, double width, double height)
    {
        Brush ink = Plain(Mix(sky.Near, Colors.Black, 0.45));
        Palm(dc, ink, new Point(width * 0.93, height + 4), height * 0.5, -0.1);
        Palm(dc, ink, new Point(width * 0.965, height + 4), height * 0.64, 0.07);
    }

    private static void Palm(DrawingContext dc, Brush ink, Point foot, double tall, double lean)
    {
        var head = new Point(foot.X + tall * lean, foot.Y - tall);
        var trunk = new StreamGeometry();
        using (StreamGeometryContext to = trunk.Open())
        {
            to.BeginFigure(foot, false, false);
            to.QuadraticBezierTo(new Point(foot.X - tall * lean * 0.6, foot.Y - tall * 0.5), head, true, false);
        }
        dc.DrawGeometry(null, new Pen(ink, Math.Max(2, tall * 0.03)) { StartLineCap = PenLineCap.Round, EndLineCap = PenLineCap.Round }, trunk);
        for (int i = 0; i < 9; i++)
        {
            double angle = Math.PI * (1.12 - 1.24 * i / 8), reach = tall * (0.3 + 0.05 * (i % 2)), x = Math.Cos(angle), y = -Math.Sin(angle);
            var tip = new Point(head.X + x * reach, head.Y + y * reach * 0.55 + reach * 0.42 * Math.Abs(x));
            var bend = new Point(head.X + x * reach * 0.55, head.Y + y * reach * 0.75 - reach * 0.12);
            var leaf = new StreamGeometry();
            using (StreamGeometryContext to = leaf.Open())
            {
                to.BeginFigure(head, true, true);
                to.QuadraticBezierTo(bend, tip, false, false);
                to.QuadraticBezierTo(new Point(bend.X, bend.Y + reach * 0.2), head, false, false);
            }
            dc.DrawGeometry(ink, null, leaf);
        }
    }
}
