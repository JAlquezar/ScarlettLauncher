using System.Text.Json;

namespace ScarlettLauncher.Services.InGame;

/// <summary>What the game asks for. The state of now is always what comes back.</summary>
public sealed class GameOrder
{
    private static readonly JsonSerializerOptions Options = new(JsonSerializerDefaults.Web);

    /// <summary>state, refresh, favorite, enter, quick, answer, cancel or set.</summary>
    public string Do { get; set; } = "";
    public string Address { get; set; } = "";
    public string Name { get; set; } = "";
    /// <summary>The folder of the plugin that asks: with several ports, the game that is open may not be of the one that is chosen here.</summary>
    public string Mods { get; set; } = "";
    /// <summary>The number of the list that it already has. Below zero, it does not want it.</summary>
    public int Seen { get; set; } = -1;
    /// <summary>Of the question that it answers.</summary>
    public int Number { get; set; }
    public bool Yes { get; set; }
    public bool Always { get; set; }
    public bool Remember { get; set; }
    public string Text { get; set; } = "";
    public Dictionary<string, string> Values { get; set; } = new();

    public static GameOrder? Parse(string line)
    {
        try
        {
            GameOrder? order = JsonSerializer.Deserialize<GameOrder>(line, Options);
            if (order is null || string.IsNullOrEmpty(order.Do)) return null;
            order.Address = (order.Address ?? "").Trim();
            (order.Name, order.Mods, order.Text, order.Values) = (order.Name ?? "", order.Mods ?? "", order.Text ?? "", order.Values ?? new());
            return order;
        }
        catch (JsonException) { return null; }
    }
}
