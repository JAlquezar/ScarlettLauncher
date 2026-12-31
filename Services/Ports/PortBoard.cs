namespace ScarlettLauncher.Services;

public enum PortOrder { Score, Fps, Vram, Name }

public enum PortFilter { MyGpu, All, Installed }

/// <summary>One line of the ranking: a port, what is measured of it, and how it stands on this PC.</summary>
public sealed record PortRow(
    RunnerProfile Port, LabPort? Lab, int? Place, LabNumbers Numbers, bool NumbersOfThisMaker, bool Installed, bool InCatalog, bool FitsGpu)
{
    public double? Score => Lab?.Everyone.Score;
}

/// <summary>
/// Joins the ports Scarlett knows with the ranking of PortWatch. A port that is only in the ranking is offered
/// too, marked as one that nobody here has looked at.
/// </summary>
public static class PortBoard
{
    /// <summary>
    /// Not offered from the ranking: LarpCity was taken down by its owners' request to GitHub, and it is a
    /// decision of the project not to look for it elsewhere. Who has it installed keeps it.
    /// </summary>
    private static readonly HashSet<string> NotOffered = new(StringComparer.OrdinalIgnoreCase) { "larpcity" };

    public static IReadOnlyList<PortRow> Build(
        IReadOnlyList<RunnerProfile> ports, LabSnapshot? lab, string? vendor, Func<RunnerProfile, bool> isInstalled)
    {
        var rows = new List<PortRow>();
        var taken = new HashSet<string>(NotOffered, StringComparer.OrdinalIgnoreCase);
        var repos = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (RunnerProfile port in ports)
        {
            bool installed = isInstalled(port);
            if (port.PortWatchId.Length > 0) taken.Add(port.PortWatchId);
            if (port.Repo is { } repo) repos.Add(repo.Key);
            foreach (string mirror in port.Mirrors)
                if (RepoSource.Parse(mirror) is { } other) repos.Add(other.Key);
            if (port.Retired && !installed) continue;
            rows.Add(Row(port, lab?.Find(port.PortWatchId), vendor, installed, inCatalog: true));
        }

        foreach (LabPort found in lab?.Ports ?? [])
        {
            if (!found.IsLive || !found.RunsOnWindows || found.Everyone.Score is not > 0 || !taken.Add(found.Id)) continue;
            if (RepoSource.Parse(found.Repo) is not { } source || !repos.Add(source.Key)) continue;
            RunnerProfile port = RunnerCatalog.CreateCustom(found.Name, source, found.Id, string.Join(" / ", found.Gpus));
            if (found.About.Length > 0) port.Description = found.About;
            rows.Add(Row(port, found, vendor, isInstalled(port), inCatalog: false));
        }

        // The place is the one in the whole ranking: it does not change with the filters.
        int place = 0;
        return
        [
            .. rows.OrderByDescending(r => r.Score ?? -1).ThenByDescending(r => r.Lab?.Everyone.Testers ?? 0)
                .Select(r => r.Score is > 0 ? r with { Place = ++place } : r),
        ];
    }

    private static PortRow Row(RunnerProfile port, LabPort? lab, string? vendor, bool installed, bool inCatalog)
    {
        (LabNumbers numbers, bool own) = lab?.For(vendor) ?? (LabNumbers.None, false);
        // A port that names no maker (one added by hand) is not known to be for another card.
        bool saysWhich = new[] { "NVIDIA", "AMD", "Intel" }.Any(m => port.GpuTag.Contains(m, StringComparison.OrdinalIgnoreCase));
        bool fits = string.IsNullOrEmpty(vendor) || !saysWhich || port.GpuTag.Contains(vendor, StringComparison.OrdinalIgnoreCase);
        return new PortRow(port, lab, null, numbers, own, installed, inCatalog, fits);
    }

    public static IReadOnlyList<PortRow> Select(IReadOnlyList<PortRow> rows, PortFilter filter, PortOrder order, string search)
    {
        string wanted = search.Trim();
        IEnumerable<PortRow> list = rows.Where(r => filter switch
        {
            PortFilter.MyGpu => (r.FitsGpu && r.Port.ManualReason != "str.ports.manual_linux") || r.Installed,
            PortFilter.Installed => r.Installed,
            _ => true,
        });
        if (wanted.Length > 0)
            list = list.Where(r => r.Port.Name.Contains(wanted, StringComparison.OrdinalIgnoreCase)
                || r.Port.RepoSlug.Contains(wanted, StringComparison.OrdinalIgnoreCase)
                || (r.Lab?.Developer.Contains(wanted, StringComparison.OrdinalIgnoreCase) ?? false));
        return order switch
        {
            PortOrder.Fps => [.. list.OrderByDescending(r => r.Numbers.Fps ?? -1)],
            PortOrder.Vram => [.. list.OrderBy(r => r.Numbers.VramGb ?? double.MaxValue)],
            PortOrder.Name => [.. list.OrderBy(r => r.Port.Name, StringComparer.CurrentCultureIgnoreCase)],
            _ => [.. list],
        };
    }

    /// <summary>PortWatch names a repository that is none of the known ones: the port may have moved.</summary>
    public static RepoSource? NewAddress(PortRow row)
    {
        if (!row.InCatalog || row.Port.IsCustom || row.Port.Retired || row.Lab is null) return null;
        RepoSource? named = RepoSource.Parse(row.Lab.Repo);
        if (named is null || named.Key == row.Port.Repo?.Key) return null;
        return row.Port.Mirrors.Any(m => RepoSource.Parse(m)?.Key == named.Key) ? null : named;
    }
}
