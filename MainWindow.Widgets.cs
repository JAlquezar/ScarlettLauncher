using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace ScarlettLauncher;

/// <summary>Small pieces that several pages build in code.</summary>
public partial class MainWindow
{
    private Border BuildCardFrame(UIElement left, UIElement actions, Brush borderBrush)
    {
        var row = new Grid();
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        Grid.SetColumn(left, 0);
        Grid.SetColumn(actions, 1);
        row.Children.Add(left);
        row.Children.Add(actions);
        return new Border
        {
            Style = (Style)FindResource("Card"),
            Margin = new Thickness(0, 0, 0, 10),
            BorderBrush = borderBrush,
            Child = row,
        };
    }

    private Button MakeButton(string text, string styleKey, bool enabled, RoutedEventHandler onClick, double leftMargin = 0)
    {
        var btn = new Button
        {
            Content = text,
            Style = (Style)FindResource(styleKey),
            IsEnabled = enabled,
            Margin = new Thickness(leftMargin, 0, 0, 0),
        };
        btn.Click += onClick;
        return btn;
    }

    private static Border MakePill(string text, Brush bg, Brush fg) => new()
    {
        Background = bg,
        CornerRadius = new CornerRadius(4),
        Padding = new Thickness(7, 2, 7, 2),
        Margin = new Thickness(8, 0, 0, 0),
        VerticalAlignment = VerticalAlignment.Center,
        Child = new TextBlock { Text = text, FontSize = 11, Foreground = fg, FontWeight = FontWeights.SemiBold },
    };

    private TextBlock MakeText(string text, string styleKey, Thickness margin = default) => new()
    {
        Text = text,
        Style = (Style)FindResource(styleKey),
        Margin = margin,
        TextWrapping = TextWrapping.Wrap,
    };
}
