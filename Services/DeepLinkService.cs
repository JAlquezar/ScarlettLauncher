using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Pipes;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Win32;

namespace ScarlettLauncher.Services;

public sealed record DeepLinkConnectTarget(
    string RawUri,
    string ServerAddress,
    string? RoomCode,
    string? ServerName);

/// <summary>
/// Parses scarlett://connect URIs, registers HKCU protocol handler, and forwards URIs over named pipes between launcher instances.
/// </summary>
public static class DeepLinkService
{
    public const string PipeName = "ScarlettLauncher.DeepLink.v1";
    public const string ProtocolScheme = "scarlett";

    public static bool TryFindDeepLinkArg(IEnumerable<string>? args, out string uri)
    {
        uri = string.Empty;
        if (args is null) return false;
        foreach (string arg in args)
        {
            if (string.IsNullOrWhiteSpace(arg)) continue;
            string trimmed = arg.Trim().Trim('"');
            if (trimmed.StartsWith("scarlett://", StringComparison.OrdinalIgnoreCase))
            {
                uri = trimmed;
                return true;
            }
        }
        return false;
    }

    public static bool TryParseConnectUri(string? rawUri, out DeepLinkConnectTarget? target)
    {
        target = null;
        if (string.IsNullOrWhiteSpace(rawUri)) return false;

        string normalized = rawUri.Trim().Trim('"');
        if (!Uri.TryCreate(normalized, UriKind.Absolute, out Uri? uri)) return false;
        if (!string.Equals(uri.Scheme, ProtocolScheme, StringComparison.OrdinalIgnoreCase)) return false;
        if (!string.Equals(uri.Host, "connect", StringComparison.OrdinalIgnoreCase) &&
            !string.Equals(uri.Host, "join", StringComparison.OrdinalIgnoreCase))
        {
            return false;
        }

        Dictionary<string, string> query = ParseQuery(uri.Query);
        string serverAddress = string.Empty;
        if (query.TryGetValue("server", out string? s) && !string.IsNullOrWhiteSpace(s))
        {
            serverAddress = s.Trim();
        }
        else if (query.TryGetValue("url", out string? u) && !string.IsNullOrWhiteSpace(u))
        {
            serverAddress = u.Trim();
        }
        else if (!string.IsNullOrWhiteSpace(uri.AbsolutePath) && uri.AbsolutePath != "/")
        {
            string pathHost = uri.AbsolutePath.Trim('/');
            if (Meet.InviteCode.Clean(pathHost) is { Length: > 0 } code) serverAddress = code;
            else if (pathHost.Contains(':', StringComparison.Ordinal) || pathHost.Contains('.', StringComparison.Ordinal))
            {
                serverAddress = pathHost.StartsWith("http", StringComparison.OrdinalIgnoreCase)
                    ? pathHost
                    : $"http://{pathHost}";
            }
        }

        if (string.IsNullOrWhiteSpace(serverAddress)) return false;

        query.TryGetValue("room", out string? room);
        query.TryGetValue("name", out string? name);

        target = new DeepLinkConnectTarget(
            normalized,
            serverAddress,
            string.IsNullOrWhiteSpace(room) ? null : room.Trim(),
            string.IsNullOrWhiteSpace(name) ? null : name.Trim());
        return true;
    }

    public static string BuildConnectUri(string serverAddress, string? roomCode = null, string? serverName = null)
    {
        var sb = new StringBuilder("scarlett://connect?server=");
        sb.Append(Uri.EscapeDataString(serverAddress.Trim()));
        if (!string.IsNullOrWhiteSpace(roomCode))
        {
            sb.Append("&room=").Append(Uri.EscapeDataString(roomCode.Trim()));
        }
        if (!string.IsNullOrWhiteSpace(serverName))
        {
            sb.Append("&name=").Append(Uri.EscapeDataString(serverName.Trim()));
        }
        return sb.ToString();
    }

    public static bool RegisterCurrentUserProtocol(
        string executablePath,
        string hkcuClassesSubkey = @"Software\Classes\scarlett")
    {
        if (string.IsNullOrWhiteSpace(executablePath)) return false;
        try
        {
            using RegistryKey? root = Registry.CurrentUser.CreateSubKey(hkcuClassesSubkey);
            if (root is null) return false;
            root.SetValue(null, "URL:Scarlett Online Protocol");
            root.SetValue("URL Protocol", string.Empty);

            using RegistryKey? commandKey = root.CreateSubKey(@"shell\open\command");
            commandKey?.SetValue(null, $"\"{executablePath}\" \"%1\"");
            return true;
        }
        catch
        {
            return false;
        }
    }

    public static bool TryForwardToRunningInstance(string rawUri, string pipeName = PipeName, int timeoutMs = 1200)
    {
        if (string.IsNullOrWhiteSpace(rawUri)) return false;
        try
        {
            using var client = new NamedPipeClientStream(".", pipeName, PipeDirection.Out);
            client.Connect(timeoutMs);
            using var writer = new StreamWriter(client, new UTF8Encoding(false)) { AutoFlush = true };
            writer.WriteLine(rawUri.Trim());
            return true;
        }
        catch
        {
            return false;
        }
    }

    public static CancellationTokenSource StartPipeListener(Action<string> onUriReceived, string pipeName = PipeName)
    {
        var cts = new CancellationTokenSource();
        _ = Task.Run(async () =>
        {
            while (!cts.IsCancellationRequested)
            {
                try
                {
                    using var server = new NamedPipeServerStream(
                        pipeName,
                        PipeDirection.In,
                        1,
                        PipeTransmissionMode.Byte,
                        PipeOptions.Asynchronous);

                    await server.WaitForConnectionAsync(cts.Token).ConfigureAwait(false);
                    using var reader = new StreamReader(server, Encoding.UTF8);
                    string? line = await reader.ReadLineAsync(cts.Token).ConfigureAwait(false);
                    if (!string.IsNullOrWhiteSpace(line))
                    {
                        onUriReceived(line.Trim());
                    }
                }
                catch (OperationCanceledException)
                {
                    break;
                }
                catch
                {
                    try { await Task.Delay(250, cts.Token).ConfigureAwait(false); } catch { break; }
                }
            }
        }, cts.Token);
        return cts;
    }

    private static Dictionary<string, string> ParseQuery(string query)
    {
        var result = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        if (string.IsNullOrWhiteSpace(query)) return result;

        string trimmed = query.TrimStart('?');
        foreach (string pair in trimmed.Split('&', StringSplitOptions.RemoveEmptyEntries))
        {
            int eq = pair.IndexOf('=');
            if (eq <= 0) continue;
            string key = Uri.UnescapeDataString(pair[..eq].Replace('+', ' '));
            string val = Uri.UnescapeDataString(pair[(eq + 1)..].Replace('+', ' '));
            result[key] = val;
        }
        return result;
    }
}
