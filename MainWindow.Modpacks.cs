using System.Windows;
using System.Windows.Controls;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private void RenderModpacks()
    {
        if (ListModpackCards is null || _config is null)
            return;

        ListModpackCards.Children.Clear();
        if (_config.Modpacks.Count == 0)
        {
            ListModpackCards.Children.Add(new TextBlock
            {
                Text = I18n.T("str.mods.packs_empty"),
                Style = (Style)FindResource("Small"),
            });
            return;
        }

        foreach (ModpackProfile pack in _config.Modpacks)
        {
            var left = new StackPanel { Margin = new Thickness(0, 0, 14, 0) };
            var top = new WrapPanel();
            top.Children.Add(new TextBlock { Text = pack.Name, Style = (Style)FindResource("H2") });
            top.Children.Add(MakePill($"{pack.EnabledModIds.Count} mods", FindBrush("Panel2"), FindBrush("Ok")));
            if (!string.IsNullOrWhiteSpace(pack.LinkedServerAddress))
                top.Children.Add(MakePill(pack.LinkedServerAddress, FindBrush("Panel2"), FindBrush("Muted")));
            left.Children.Add(top);

            string preview = pack.EnabledModIds.Count == 0
                ? I18n.T("str.mods.pack_no_mods")
                : string.Join(", ", pack.EnabledModIds.Take(6)) + (pack.EnabledModIds.Count > 6 ? "…" : "");
            left.Children.Add(new TextBlock
            {
                Text = preview,
                Style = (Style)FindResource("Small"),
                Margin = new Thickness(0, 4, 0, 0),
            });

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            actions.Children.Add(MakeButton(I18n.T("str.mods.pack_apply"), "BtnAccent", true, (_, _) =>
            {
                try
                {
                    (int en, int dis, int miss) = ModpackService.ApplyModpack(pack, ActiveRunner, _config);
                    RenderModsViews();
                    RefreshStatus();
                    SetStatus(I18n.F("str.mods.pack_applied_fmt", pack.Name, en, dis, miss));
                }
                catch (Exception ex)
                {
                    MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
                }
            }));

            actions.Children.Add(MakeButton(I18n.T("str.mods.pack_sync_current"), "Btn", true, (_, _) =>
            {
                ModpackProfile updated = ModpackService.CreateFromCurrent(pack.Name, pack.LinkedServerAddress, ActiveRunner, _config);
                pack.EnabledModIds = updated.EnabledModIds;
                ConfigStore.Save(_config);
                RenderModpacks();
                SetStatus(I18n.F("str.mods.pack_updated_fmt", pack.Name));
            }, 6));

            actions.Children.Add(MakeButton(I18n.T("str.common.delete"), "Btn", true, (_, _) =>
            {
                _config.Modpacks.Remove(pack);
                ConfigStore.Save(_config);
                RenderModpacks();
            }, 6));

            ListModpackCards.Children.Add(BuildCardFrame(left, actions, FindBrush("Stroke")));
        }
    }

    private void OnCreateModpack(object sender, RoutedEventArgs e)
    {
        string name = TxtNewPackName.Text.Trim();
        if (string.IsNullOrWhiteSpace(name))
        {
            MessageBox.Show(this, I18n.T("str.mods.pack_name_missing"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        ModpackProfile created = ModpackService.CreateFromCurrent(name, TxtNewPackServer.Text, ActiveRunner, _config);
        _config.Modpacks.Add(created);
        ConfigStore.Save(_config);
        TxtNewPackName.Clear();
        TxtNewPackServer.Clear();
        RenderModpacks();
        SetStatus(I18n.F("str.mods.pack_created_fmt", created.Name, created.EnabledModIds.Count));
    }
}
