namespace ScarlettLauncher.Services;

/// <param name="Roof">0 flat, 1 with a smaller floor on top, 2 with a mast, 3 slanted.</param>
public sealed record CityTower(double X, double Top, double Width, double Height, int Roof);

/// <param name="Tint">0 warm, which is most of them; 1 pink, 2 blue.</param>
public readonly record struct CityWindow(double X, double Y, double Width, double Height, int Tint);

/// <summary>
/// The city that stands for a server that has no picture of its own. The same server is always the same city, and its lights are
/// the people in it: one window each, so an empty server is dark and a full one shines. Here are only the measures; CityView paints them.
/// </summary>
public sealed class CityPlan
{
    public const int Skies = 7;
    private const double SmallestStep = 4.2, LargestStep = 12;

    public int Sky { get; private init; }
    public double Horizon { get; private init; }
    public double SunX { get; private init; }
    public double SunY { get; private init; }
    public double SunRadius { get; private init; }
    public IReadOnlyList<CityTower> Far { get; private init; } = [];
    public IReadOnlyList<CityTower> Near { get; private init; } = [];
    /// <summary>In the order in which they light up, so that one more person is one more light and the others stay.</summary>
    public IReadOnlyList<CityWindow> Windows { get; private init; } = [];
    public int Capacity { get; private init; }

    /// <summary>Whether there is a window for each place of the server. In a small drawing of a big server there is not.</summary>
    public bool OneEach => Capacity <= Windows.Count;

    public int Lit(int players)
    {
        if (players <= 0 || Windows.Count == 0) return 0;
        if (OneEach) return Math.Min(players, Windows.Count);
        return Math.Clamp((int)Math.Round((double)players / Capacity * Windows.Count), 1, Windows.Count);
    }

    /// <param name="stage">The big drawing leaves its left side low, because the name of the server is written there.</param>
    public static CityPlan Of(string seed, double width, double height, int capacity, bool stage)
    {
        width = Math.Max(40, width);
        height = Math.Max(30, height);
        var dice = new Dice(seed);
        double scale = height / 280, horizon = Math.Round(height * (stage ? 0.83 : 0.88));
        int sky = dice.Next(Skies);
        double sunX = width * (stage ? dice.Between(0.46, 0.6) : dice.Between(0.3, 0.62));
        double sunRadius = height * (stage ? dice.Between(0.12, 0.17) : dice.Between(0.15, 0.2));
        double sunY = horizon - height * dice.Between(0.2, 0.44);

        double room = stage ? 1 : 2.1;  // a small drawing has fewer and wider towers for its size
        List<CityTower> far = Row(dice, width, horizon, height, stage, 0.78, 20 * scale * room, 40 * scale * room);
        List<CityTower> near = Row(dice, width, horizon, height, stage, 1, 30 * scale * room, 58 * scale * room);

        int places = Math.Max(1, capacity);
        double step = Math.Max(SmallestStep, LargestStep * Math.Max(0.55, scale));
        List<CityWindow> windows = WindowsOf(near, horizon, step);
        while (windows.Count < places && step > SmallestStep)
        {
            step = Math.Max(SmallestStep, step * 0.88);
            windows = WindowsOf(near, horizon, step);
        }
        for (int i = windows.Count - 1; i > 0; i--)
        {
            int j = dice.Next(i + 1);
            (windows[i], windows[j]) = (windows[j], windows[i]);
        }
        for (int i = 0; i < windows.Count; i++) windows[i] = windows[i] with { Tint = dice.Next(9) switch { 0 => 1, 1 => 2, _ => 0 } };

        return new CityPlan
        {
            Sky = sky, Horizon = horizon, SunX = sunX, SunY = sunY, SunRadius = sunRadius,
            Far = far, Near = near, Windows = windows, Capacity = places,
        };
    }

    private static List<CityTower> Row(Dice dice, double width, double horizon, double height, bool stage, double tall, double narrowest, double widest)
    {
        var row = new List<CityTower>();
        double x = -dice.Between(0, widest / 2);
        while (x < width)
        {
            double wide = Math.Round(dice.Between(narrowest, widest));
            double at = Math.Clamp((x + wide / 2) / width, 0, 1);
            double rise = stage ? 0.16 + 0.5 * Hill(at, 0.74, 0.2) + 0.12 * Hill(at, 0.97, 0.08) : 0.4 + 0.24 * Hill(at, 0.4, 0.3);
            double high = Math.Round(height * rise * tall * dice.Between(0.62, 1.12));
            row.Add(new CityTower(Math.Round(x), horizon - high, wide, high, dice.Next(4)));
            x += wide + Math.Round(dice.Between(-3, stage ? 7 : 3));
        }
        return row;
    }

    private static double Hill(double at, double middle, double spread) => Math.Exp(-(at - middle) * (at - middle) / (2 * spread * spread));

    private static List<CityWindow> WindowsOf(List<CityTower> towers, double horizon, double step)
    {
        var all = new List<CityWindow>();
        double down = step * 1.25, wide = Math.Max(1.5, Math.Round(step * 0.5)), high = Math.Max(2, Math.Round(step * 0.58));
        for (int t = 0; t < towers.Count; t++)
        {
            CityTower tower = towers[t];
            // The next one stands a little over this one, and a light behind a wall would not be seen.
            double right = Math.Min(tower.X + tower.Width, t + 1 < towers.Count ? towers[t + 1].X : double.MaxValue);
            double left = Math.Max(tower.X, t > 0 ? towers[t - 1].X + towers[t - 1].Width : double.MinValue);
            int columns = (int)((right - left - step * 0.5) / step), rows = (int)((tower.Height - step) / down);
            if (columns < 1 || rows < 1) continue;
            double x0 = left + (right - left - (columns - 1) * step - wide) / 2, y0 = tower.Top + step * 0.8;
            for (int r = 0; r < rows; r++)
                for (int c = 0; c < columns; c++)
                {
                    double x = Math.Round(x0 + c * step), y = Math.Round(y0 + r * down);
                    if (x >= 0 && y + high < horizon - 1) all.Add(new CityWindow(x, y, wide, high, 0));
                }
        }
        return all;
    }

    /// <summary>Numbers that are always the same for the same text, in any computer and any version of .NET.</summary>
    private sealed class Dice
    {
        private ulong _state = 14695981039346656037;

        public Dice(string seed)
        {
            foreach (char c in seed) _state = (_state ^ c) * 1099511628211;
        }

        private ulong Roll()
        {
            ulong z = _state += 0x9E3779B97F4A7C15;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EB;
            return z ^ (z >> 31);
        }

        public int Next(int below) => (int)(Roll() % (ulong)below);

        public double Between(double low, double high) => low + (high - low) * ((Roll() >> 11) / (double)(1UL << 53));
    }
}
