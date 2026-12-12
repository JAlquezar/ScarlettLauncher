using System.Net.Http;
using System.Text.Json;

namespace ScarlettLauncher.Services;

/// <summary>
/// Polls a connected ScarlettServer session for live global announcements, kicks, admin commands,
/// and transient server restarts with automatic reconnect detection.
/// </summary>
public sealed class LiveSessionMonitor : IDisposable
{
    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromSeconds(4) };

    private CancellationTokenSource? _cts;
    private int _failureStreak;
    private bool _offlineNoticeRaised;

    public bool IsActive { get; private set; }
    public string ServerName { get; private set; } = "";
    public string ServerUrl { get; private set; } = "";
    public string SessionToken { get; private set; } = "";

    public event Action<string>? AnnouncementReceived;
    public event Action<string, string>? AdminActionReceived;
    public event Action<string>? Kicked;
    public event Action<string>? ConnectionLost;
    public event Action<string>? Reconnected;

    public void Start(string serverAddress, string sessionToken, string serverName)
    {
        Stop();
        string baseUrl = ScarlettServerClient.NormalizeBaseUrl(serverAddress);
        if (string.IsNullOrWhiteSpace(baseUrl) || string.IsNullOrWhiteSpace(sessionToken))
            return;

        ServerUrl = baseUrl;
        SessionToken = sessionToken;
        ServerName = string.IsNullOrWhiteSpace(serverName) ? baseUrl : serverName;
        _failureStreak = 0;
        _offlineNoticeRaised = false;
        IsActive = true;

        _cts = new CancellationTokenSource();
        _ = PollLoopAsync(_cts.Token);
    }

    public void Stop()
    {
        IsActive = false;
        CancellationTokenSource? cts = _cts;
        _cts = null;
        if (cts is not null)
        {
            cts.Cancel();
            cts.Dispose();
        }
    }

    private async Task PollLoopAsync(CancellationToken ct)
    {
        while (!ct.IsCancellationRequested)
        {
            try
            {
                await Task.Delay(TimeSpan.FromSeconds(2), ct);
                string url = $"{ServerUrl}/api/commands/poll?token={Uri.EscapeDataString(SessionToken)}&consumer=launcher";
                using HttpResponseMessage res = await Http.GetAsync(url, ct);
                string body = await res.Content.ReadAsStringAsync(ct);

                if (res.StatusCode == System.Net.HttpStatusCode.Unauthorized)
                {
                    ProcessUnauthorized(body);
                    return;
                }

                if (res.IsSuccessStatusCode)
                {
                    if (_offlineNoticeRaised)
                    {
                        _offlineNoticeRaised = false;
                        Reconnected?.Invoke(ServerName);
                    }
                    _failureStreak = 0;
                    DispatchCommands(body);
                }
            }
            catch (OperationCanceledException)
            {
                break;
            }
            catch
            {
                _failureStreak++;
                if (_failureStreak >= 2 && !_offlineNoticeRaised)
                {
                    _offlineNoticeRaised = true;
                    ConnectionLost?.Invoke(ServerName);
                }

                if (_offlineNoticeRaised)
                    await TryProbeRecoveryAsync(ct);
            }
        }
    }

    private async Task TryProbeRecoveryAsync(CancellationToken ct)
    {
        try
        {
            RemoteServerInfo? info = await ScarlettServerClient.GetServerInfoAsync(ServerUrl, ct);
            if (info is not null && _offlineNoticeRaised)
            {
                _offlineNoticeRaised = false;
                _failureStreak = 0;
                Reconnected?.Invoke(info.Name);
            }
        }
        catch (OperationCanceledException) { /* exit cleanly */ }
        catch { /* still restarting */ }
    }

    private void ProcessUnauthorized(string body)
    {
        string reason = "Sesión finalizada por el servidor.";
        bool wasKicked = false;
        try
        {
            using JsonDocument doc = JsonDocument.Parse(body);
            wasKicked = doc.RootElement.TryGetProperty("kicked", out JsonElement k) && k.GetBoolean();
            if (doc.RootElement.TryGetProperty("reason", out JsonElement r) && r.ValueKind == JsonValueKind.String)
                reason = r.GetString() ?? reason;
        }
        catch { /* keep default reason */ }

        Stop();
        if (wasKicked)
            Kicked?.Invoke(reason);
    }

    private void DispatchCommands(string body)
    {
        if (string.IsNullOrWhiteSpace(body)) return;
        try
        {
            using JsonDocument doc = JsonDocument.Parse(body);
            if (!doc.RootElement.TryGetProperty("commands", out JsonElement cmds) || cmds.ValueKind != JsonValueKind.Array)
                return;

            foreach (JsonElement cmd in cmds.EnumerateArray())
            {
                string type = cmd.TryGetProperty("type", out JsonElement t) ? (t.GetString() ?? "") : "";
                if (!cmd.TryGetProperty("payload", out JsonElement payload))
                    continue;

                if (type.Equals("announce", StringComparison.OrdinalIgnoreCase))
                {
                    string text = payload.TryGetProperty("text", out JsonElement tx)
                        ? (tx.GetString() ?? "")
                        : (payload.TryGetProperty("message", out JsonElement m) ? (m.GetString() ?? "") : "");
                    if (!string.IsNullOrWhiteSpace(text))
                        AnnouncementReceived?.Invoke(text);
                }
                else if (!string.IsNullOrWhiteSpace(type))
                {
                    AdminActionReceived?.Invoke(type, payload.GetRawText());
                }
            }
        }
        catch
        {
            // Malformed poll response ignored cleanly.
        }
    }

    public void Dispose() => Stop();
}
