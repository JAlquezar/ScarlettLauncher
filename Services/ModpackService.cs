namespace ScarlettLauncher.Services;

/// <summary>
/// Snapshots and applies named mod profiles (Modpacks) optionally linked to a server address.
/// </summary>
public static class ModpackService
{
    public static ModpackProfile CreateFromCurrent(
        string name,
        string? linkedServerAddress,
        RunnerProfile runner,
        AppConfig config)
    {
        List<string> enabledIds = ModManager.LoadAllMods(runner, config)
            .Where(m => m.Enabled)
            .Select(m => m.Id)
            .Distinct(StringComparer.OrdinalIgnoreCase)
            .ToList();

        return new ModpackProfile
        {
            Id = $"pack-{Guid.NewGuid():N}"[..14],
            Name = string.IsNullOrWhiteSpace(name) ? "Modpack" : name.Trim(),
            LinkedServerAddress = (linkedServerAddress ?? string.Empty).Trim(),
            EnabledModIds = enabledIds,
        };
    }

    public static (int Enabled, int Disabled, int Missing) ApplyModpack(
        ModpackProfile pack,
        RunnerProfile runner,
        AppConfig config)
    {
        var target = new HashSet<string>(pack.EnabledModIds ?? [], StringComparer.OrdinalIgnoreCase);
        IReadOnlyList<InstalledModRecord> installed = ModManager.LoadAllMods(runner, config);

        int enabled = 0;
        int disabled = 0;
        foreach (InstalledModRecord mod in installed)
        {
            bool shouldEnable = target.Contains(mod.Id);
            if (shouldEnable && !mod.Enabled)
            {
                ModManager.SetModEnabled(mod.Id, true, runner, config);
                enabled++;
            }
            else if (!shouldEnable && mod.Enabled)
            {
                ModManager.SetModEnabled(mod.Id, false, runner, config);
                disabled++;
            }
        }

        var installedSet = installed.Select(m => m.Id).ToHashSet(StringComparer.OrdinalIgnoreCase);
        int missing = target.Count(id => !installedSet.Contains(id));
        return (enabled, disabled, missing);
    }
}
