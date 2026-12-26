using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Documents;
using System.Windows.Media;

namespace ScarlettLauncher.Services.Joining;

/// <summary>The little of Markdown that a card may use: **bold**, _italic_ and [links](https://...).</summary>
public static partial class CardText
{
    [GeneratedRegex(@"\*\*(?<b>.+?)\*\*|(?<![\w])_(?<i>[^_]+?)_(?![\w])|(?<!\*)\*(?<i>[^*\s][^*]*?)\*(?!\*)|\[(?<t>[^\]]+)\]\((?<u>[^)\s]+)\)", RegexOptions.Singleline)]
    private static partial Regex Marks();

    public static IEnumerable<Inline> Read(string text, Brush linkBrush, Action<string> open)
    {
        int at = 0;
        foreach (Match m in Marks().Matches(text))
        {
            if (m.Index > at) yield return new Run(text[at..m.Index]);
            at = m.Index + m.Length;
            if (m.Groups["b"].Success) yield return new Bold(new Run(m.Groups["b"].Value));
            else if (m.Groups["i"].Success) yield return new Italic(new Run(m.Groups["i"].Value));
            else if (Web(m.Groups["u"].Value) is { } url)
            {
                var link = new Hyperlink(new Run(m.Groups["t"].Value)) { Foreground = linkBrush, ToolTip = url };
                link.Click += (_, _) => open(url);
                yield return link;
            }
            else yield return new Run(m.Groups["t"].Value);
        }
        if (at < text.Length) yield return new Run(text[at..]);
    }

    /// <summary>The address if it is one of a web page, and nothing else: a card must not open programs.</summary>
    public static string? Web(string? address) =>
        Uri.TryCreate(address, UriKind.Absolute, out Uri? u) && u.Scheme is "https" or "http" && u!.Host.Length > 0 ? u.AbsoluteUri : null;
}
