namespace ScarlettLauncher.Services;

/// <summary>
/// One entry to a server at a time. The server only keeps the last session of a player: with two entries at once, the slower one
/// ended last and left in the disk a session that no longer existed, and the game could not connect (2026-12-23).
/// </summary>
public sealed class JoinGate
{
    private bool _busy;
    public bool Busy => _busy;
    private string _address = "";

    /// <summary>Somebody asked for the game to be opened afterwards, in this entry or in one to the same server that was asked for meanwhile.</summary>
    public bool LaunchAfter { get; private set; }

    /// <returns>False while another entry is under way: that one goes on and this one is not needed.</returns>
    public bool TryEnter(string address, bool launchAfter)
    {
        if (_busy)
        {
            // Asking for another server must not open the game in this one.
            LaunchAfter |= launchAfter && string.Equals(address.Trim(), _address, StringComparison.OrdinalIgnoreCase);
            return false;
        }
        (_busy, _address, LaunchAfter) = (true, address.Trim(), launchAfter);
        return true;
    }

    public void Leave() => (_busy, _address, LaunchAfter) = (false, "", false);
}
