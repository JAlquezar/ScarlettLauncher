using System.ComponentModel;
using System.Windows.Media;
using ScarlettLauncher.Services;
using ScarlettLauncher.Views;

namespace ScarlettLauncher;

/// <summary>What one row of the list shows. It is updated in place, so the list keeps its scroll and its choice.</summary>
public sealed class ServerCardView(ServerEndpoint server, ServerFace face, bool favorite, Action<ServerCardView>? askPicture = null) : INotifyPropertyChanged
{
    private static readonly Brush Plain = Frozen(0xE6, 0xEA, 0xF1), Good = Frozen(0x6F, 0xE0, 0xA6), Notice = Frozen(0xFF, 0xC8, 0x57), Bad = Frozen(0xFF, 0x9A, 0xA4);
    private ImageSource? _picture;
    private bool _asked;

    public event PropertyChangedEventHandler? PropertyChanged;

    public ServerEndpoint Server { get; private set; } = server;
    public ServerFace Face { get; private set; } = face;
    public bool IsFavorite { get; private set; } = favorite;

    /// <summary>The picture of the server is asked for when its row comes into sight, and not before.</summary>
    public ImageSource Photo
    {
        get
        {
            if (!_asked && Server.BannerUrl.Length > 0)
            {
                _asked = true;
                askPicture?.Invoke(this);
            }
            ImageSource photo = _picture ?? PlacePhotos.SmallOf(Server.Id);
            return Face.Dark ? PlacePhotos.GreyOf(photo) : photo;
        }
    }

    /// <summary>The line under the name: what is worth knowing before choosing it, or else what the server says of itself.</summary>
    public string Line => Face.Note.Length > 0 ? Face.Note : Face.About;
    public ServerTone Tone => Face.Note.Length > 0 ? Face.Tone : ServerTone.Plain;
    public string Spoken => string.Join(", ", new[] { Face.Name, Face.People, Face.Ping, Face.Note, IsFavorite ? I18n.T("str.servers.favorite") : "" }.Where(t => t.Length > 0));

    public static Brush BrushOf(ServerTone tone) => tone switch { ServerTone.Good => Good, ServerTone.Notice => Notice, ServerTone.Bad => Bad, _ => Plain };

    public void Update(ServerEndpoint next, ServerFace face, bool favorite)
    {
        (Server, Face, IsFavorite) = (next, face, favorite);
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));
    }

    public void SetPicture(ImageSource picture)
    {
        _picture = picture;
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));
    }

    private static SolidColorBrush Frozen(byte r, byte g, byte b)
    {
        var brush = new SolidColorBrush(Color.FromRgb(r, g, b));
        brush.Freeze();
        return brush;
    }
}
