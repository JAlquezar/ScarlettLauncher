using System.Collections.Concurrent;
using System.IO;
using System.Security.Cryptography;

namespace ScarlettLauncher.Services;

public enum ModIntegrityState
{
    ActiveValid,
    ActiveOutdated,
    Disabled,
    Missing,
}

/// <summary>
/// Concurrent FiveM-style server probing (<see cref="SemaphoreSlim"/>), multi-criteria
/// filtering/sorting, and pre-connect SHA-256 mod integrity evaluation.
/// </summary>
public static class ServerBrowserTools
{
    public static void ApplyLiveInfo(ServerEndpoint server, RemoteServerInfo info)
    {
        server.HasPassword = info.HasPassword;
        server.PlayersOnline = info.PlayersOnline;
        server.MaxPlayers = info.MaxPlayers;
        server.Motd = info.Motd ?? "";
        server.Tags = info.Tags ?? [];
        server.BannerUrl = info.BannerUrl ?? "";
        server.RulesText = info.RulesText ?? "";
        server.DiscordUrl = info.DiscordUrl ?? "";
        server.WebsiteUrl = info.WebsiteUrl ?? "";
        server.WhitelistEnabled = info.WhitelistEnabled;
        server.RequiredModsCount = info.RequiredModsCount;
        server.TransportMode = string.IsNullOrWhiteSpace(info.TransportMode) ? "native-udp" : info.TransportMode;
        server.LiveHostName = info.Name ?? "";
        server.ServerVersion = info.ServerVersion ?? "";
        server.ProtocolVersion = info.ProtocolVersion;
        if (!string.IsNullOrWhiteSpace(info.Description))
            server.Description = info.Description;
        if (!string.IsNullOrWhiteSpace(info.Region))
            server.Region = info.Region;
    }

    public static async Task<Dictionary<string, ServerProbeResult>> ProbeAllConcurrentAsync(
        IEnumerable<ServerEndpoint> servers,
        int maxConcurrency,
        CancellationToken ct)
    {
        var results = new ConcurrentDictionary<string, ServerProbeResult>(StringComparer.OrdinalIgnoreCase);
        using var gate = new SemaphoreSlim(Math.Clamp(maxConcurrency, 1, 16));

        Task[] tasks = servers.Select(async srv =>
        {
            await gate.WaitAsync(ct);
            try
            {
                results[srv.Id] = await OnlineDirectory.ProbeAsync(srv, ct);
            }
            catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
            catch (Exception ex)
            {
                results[srv.Id] = new ServerProbeResult(srv.Id, false, null, ex.Message);
            }
            finally
            {
                gate.Release();
            }
        }).ToArray();

        await Task.WhenAll(tasks);
        return new Dictionary<string, ServerProbeResult>(results, StringComparer.OrdinalIgnoreCase);
    }

    public static List<ServerEndpoint> FilterAndSort(
        IReadOnlyList<ServerEndpoint> all,
        AppConfig config,
        IReadOnlyDictionary<string, ServerProbeResult> probes,
        string tabFilter,
        string sortMode,
        string regionFilter,
        bool hideLocked,
        string searchText)
    {
        string q = (searchText ?? string.Empty).Trim();
        string reg = (regionFilter ?? string.Empty).Trim();

        IEnumerable<ServerEndpoint> query = all.Where(s =>
        {
            if (tabFilter == "favs" && !IsFavorite(config, s)) return false;
            if (tabFilter == "recent" && FindRecent(config, s) is null) return false;
            if (hideLocked && s.HasPassword) return false;
            if (!string.IsNullOrEmpty(reg) && !s.Region.Contains(reg, StringComparison.OrdinalIgnoreCase)) return false;

            if (string.IsNullOrEmpty(q)) return true;
            return s.Name.Contains(q, StringComparison.OrdinalIgnoreCase)
                || s.Address.Contains(q, StringComparison.OrdinalIgnoreCase)
                || s.Region.Contains(q, StringComparison.OrdinalIgnoreCase)
                || s.Description.Contains(q, StringComparison.OrdinalIgnoreCase)
                || s.Tags.Any(t => t.Contains(q, StringComparison.OrdinalIgnoreCase));
        });

        return sortMode switch
        {
            "ping" => query
                .OrderBy(s => probes.TryGetValue(s.Id, out var p) && p.Reachable ? 0 : 1)
                .ThenBy(s => probes.TryGetValue(s.Id, out var p) && p.LatencyMs.HasValue ? p.LatencyMs.Value : int.MaxValue)
                .ThenBy(s => s.Name, StringComparer.OrdinalIgnoreCase)
                .ToList(),

            "players" => query
                .OrderByDescending(s => s.PlayersOnline)
                .ThenByDescending(s => s.MaxPlayers)
                .ThenBy(s => s.Name, StringComparer.OrdinalIgnoreCase)
                .ToList(),

            "rising" => query
                .OrderByDescending(s => s.Gained)
                .ThenByDescending(s => s.PlayersOnline)
                .ThenBy(s => s.Name, StringComparer.OrdinalIgnoreCase)
                .ToList(),

            "recent" => query
                .OrderByDescending(s => FindRecent(config, s)?.LastJoinedUtc ?? DateTimeOffset.MinValue)
                .ThenBy(s => s.Name, StringComparer.OrdinalIgnoreCase)
                .ToList(),

            _ => query
                .OrderByDescending(s => IsFavorite(config, s))
                .ThenByDescending(s => s.PlayersOnline)
                .ThenBy(s => s.Name, StringComparer.OrdinalIgnoreCase)
                .ToList(),
        };
    }

    public static ModIntegrityState EvaluateModIntegrity(
        RemoteServerMod remote,
        InstalledModRecord? local,
        RunnerProfile runner,
        AppConfig config)
    {
        if (local is null)
            return ModIntegrityState.Missing;
        if (!local.Enabled)
            return ModIntegrityState.Disabled;

        if (!string.IsNullOrWhiteSpace(remote.Sha256) && !string.IsNullOrWhiteSpace(remote.FileName))
        {
            string runnerRoot = PortFolders.ModsRoot(runner, config);
            string? relMatch = local.Files.FirstOrDefault(f =>
                Path.GetFileName(f).Equals(remote.FileName, StringComparison.OrdinalIgnoreCase));
            if (!string.IsNullOrEmpty(relMatch))
            {
                string full = Path.Combine(runnerRoot, relMatch.Replace('/', Path.DirectorySeparatorChar));
                if (File.Exists(full))
                {
                    using FileStream fs = File.OpenRead(full);
                    string actual = Convert.ToHexString(SHA256.HashData(fs)).ToLowerInvariant();
                    if (!actual.Equals(remote.Sha256.Trim(), StringComparison.OrdinalIgnoreCase))
                        return ModIntegrityState.ActiveOutdated;
                }
            }
        }

        return ModIntegrityState.ActiveValid;
    }

    private static bool IsFavorite(AppConfig config, ServerEndpoint srv) =>
        config.FavoriteServers.Any(f =>
            (!string.IsNullOrWhiteSpace(srv.Id) && f.ServerId.Equals(srv.Id, StringComparison.OrdinalIgnoreCase))
            || f.Address.Equals(srv.Address, StringComparison.OrdinalIgnoreCase));

    private static RecentServerEntry? FindRecent(AppConfig config, ServerEndpoint srv) =>
        config.RecentServers.FirstOrDefault(r =>
            (!string.IsNullOrWhiteSpace(srv.Id) && r.ServerId.Equals(srv.Id, StringComparison.OrdinalIgnoreCase))
            || r.Address.Equals(srv.Address, StringComparison.OrdinalIgnoreCase));
}
