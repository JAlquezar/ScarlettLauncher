using System;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

/// <summary>
/// Redacts IP addresses, room codes, ports, and player tokens when Streamer Privacy Mode is active or when exporting crash bundles.
/// </summary>
public static class StreamerPrivacyService
{
    private static readonly Regex Ipv4WithPortRegex = new(
        @"\b(?:\d{1,3}\.){3}\d{1,3}(?::\d{1,5})?\b",
        RegexOptions.Compiled);

    private static readonly Regex UrlHostPortRegex = new(
        @"\b(https?://)([^/\s:]+)(:\d{2,5})?",
        RegexOptions.Compiled | RegexOptions.IgnoreCase);

    private static readonly Regex SecretHeaderRegex = new(
        @"(?i)(admin[_-]?key|rcon[_-]?secret|session[_-]?token|bearer|ticket|token|password|secret)\s*[:=]\s*([^\s,;""']+)",
        RegexOptions.Compiled);

    private static readonly Regex ScarlettUriRegex = new(
        @"scarlett://[^\s""'<>]+",
        RegexOptions.Compiled | RegexOptions.IgnoreCase);

    private static readonly Regex WindowsUserBackslashRegex = new(
        @"([A-Za-z]:\\Users\\)[^\\\/\s""'<>]+",
        RegexOptions.Compiled | RegexOptions.IgnoreCase);

    private static readonly Regex WindowsUserSlashRegex = new(
        @"([A-Za-z]:/Users/)[^\\\/\s""'<>]+",
        RegexOptions.Compiled | RegexOptions.IgnoreCase);

    public static string MaskServerAddress(string? address, bool privacyEnabled)
    {
        if (string.IsNullOrWhiteSpace(address)) return string.Empty;
        if (!privacyEnabled) return address;
        return Uri.TryCreate(address.Trim(), UriKind.Absolute, out Uri? uri)
            ? $"{uri.Scheme}://[hidden-host]"
            : "[hidden-server]";
    }

    public static string MaskRoomCode(string? roomCode, bool privacyEnabled)
    {
        if (string.IsNullOrWhiteSpace(roomCode)) return string.Empty;
        if (!privacyEnabled) return roomCode;
        string trimmed = roomCode.Trim();
        return trimmed.Length <= 2 ? "**" : $"{trimmed[..2]}***";
    }

    public static string MaskPlayerId(string? playerId, bool privacyEnabled)
    {
        if (string.IsNullOrWhiteSpace(playerId)) return string.Empty;
        if (!privacyEnabled) return playerId;
        string trimmed = playerId.Trim();
        return trimmed.Length <= 8
            ? "player-****"
            : $"{trimmed[..6]}...{trimmed[^4..]}";
    }

    public static string RedactSensitiveText(string? input)
    {
        if (string.IsNullOrEmpty(input)) return string.Empty;
        string output = ScarlettUriRegex.Replace(input, "scarlett://[redacted]");
        output = SecretHeaderRegex.Replace(output, "$1=[REDACTED]");
        output = UrlHostPortRegex.Replace(output, "$1[redacted-host]");
        output = Ipv4WithPortRegex.Replace(output, "[redacted-ip]");
        output = WindowsUserBackslashRegex.Replace(output, "$1[redacted-user]");
        output = WindowsUserSlashRegex.Replace(output, "$1[redacted-user]");
        string user = Environment.UserName;
        if (!string.IsNullOrWhiteSpace(user) && user.Length >= 3)
            output = output.Replace(user, "[redacted-user]", StringComparison.OrdinalIgnoreCase);
        return output;
    }
}
