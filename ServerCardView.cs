using System.ComponentModel;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>What one postcard of the list shows. It is updated in place, so the list keeps its scroll, its choice and its cities.</summary>
public sealed class ServerCardView(ServerEndpoint server, ServerFace face, bool favorite) : INotifyPropertyChanged
{
    private static readonly Brush Plain = Frozen(0xD5, 0xDB, 0xE6), Good = Frozen(0x5F, 0xD6, 0x98), Notice = Frozen(0xF0, 0xB4, 0x29), Bad = Frozen(0xFF, 0x8A, 0x96);

    public event PropertyChangedEventHandler? PropertyChanged;

    public ServerEndpoint Server { get; private set; } = server;
    public ServerFace Face { get; private set; } = face;
    public bool IsFavorite { get; private set; } = favorite;
    public Brush? Picture { get; private set; }

    public string Seed => Server.Id;
    public int Players => Server.PlayersOnline;
    public int Capacity => Server.MaxPlayers;
    public bool HasNote => Face.Note.Length > 0;
    public bool HasPicture => Picture is not null;
    public Brush NoteBrush => BrushOf(Face.Tone);
    public string Spoken => string.Join(", ", new[] { Face.Name, Face.People, Face.Ping, Face.Note, IsFavorite ? I18n.T("str.servers.favorite") : "" }.Where(t => t.Length > 0));

    public static Brush BrushOf(ServerTone tone) => tone switch { ServerTone.Good => Good, ServerTone.Notice => Notice, ServerTone.Bad => Bad, _ => Plain };

    public void Update(ServerEndpoint next, ServerFace face, bool favorite)
    {
        (Server, Face, IsFavorite) = (next, face, favorite);
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));
    }

    public void SetPicture(ImageSource picture)
    {
        Picture = new ImageBrush(picture) { Stretch = Stretch.UniformToFill };
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));
    }

    private static SolidColorBrush Frozen(byte r, byte g, byte b)
    {
        var brush = new SolidColorBrush(Color.FromRgb(r, g, b));
        brush.Freeze();
        return brush;
    }
}
