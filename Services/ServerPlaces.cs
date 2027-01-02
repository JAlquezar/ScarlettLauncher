namespace ScarlettLauncher.Services;

/// <summary>The photograph that stands for a server that has no picture of its own. It comes from the id of the server, and two that are in the list together have different ones while there are enough.</summary>
public sealed class ServerPlaces(int photos)
{
    private readonly Dictionary<string, int> _taken = new(StringComparer.OrdinalIgnoreCase);

    public int Of(string id)
    {
        if (photos <= 0) return 0;
        if (_taken.TryGetValue(id, out int mine)) return mine;
        int at = First(id, photos);
        if (_taken.Count < photos)
            while (_taken.ContainsValue(at)) at = (at + 1) % photos;
        return _taken[id] = at;
    }

    /// <summary>The hub gives the servers in any order: those that want the same photograph have to be asked for always in the same one.</summary>
    public void Settle(IEnumerable<string> ids)
    {
        foreach (string id in ids.Order(StringComparer.OrdinalIgnoreCase)) Of(id);
    }

    private static int First(string id, int photos)
    {
        uint sum = 2166136261;
        foreach (char c in id.ToLowerInvariant()) sum = (sum ^ c) * 16777619;
        return (int)((sum ^ (sum >> 15)) % (uint)photos);
    }
}
