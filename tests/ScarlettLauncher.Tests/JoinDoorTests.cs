using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Documents;
using System.Windows.Media;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>The wait at the door of a server, and the forms that its resources show.</summary>
[Collection("I18n")]
public sealed class JoinDoorTests : IDisposable
{
    private readonly string _dir = Path.Combine(Path.GetTempPath(), $"scarlett-door-{Guid.NewGuid():N}");
    private static readonly UserProfile Player = new() { PlayerId = "p-1", Nickname = "Tester" };
    public JoinDoorTests() { Directory.CreateDirectory(_dir); I18n.Apply("en"); }
    public void Dispose() => Directory.Delete(_dir, recursive: true);

    private Task<JoinServerResult> Join(FakeServer srv, JoinDoor? door) =>
        ScarlettServerClient.JoinServerAsync(srv.Address, Player, null, [], default, identityKeyPath: Path.Combine(_dir, "identity.json"), door: door);

    private static string Waiting(int version, string message, int card = 0) =>
        JsonSerializer.Serialize(new { ok = false, code = "waiting", ticket = "t1", version, message, cardId = card, card = card == 0 ? "" : "{}" });

    [Fact]
    public async Task Waits_ShowsEachText_SendsTheAnswerOnce_AndEntersWithTheSameKey()
    {
        var bodies = new List<string>();
        int asked = 0;
        await using var srv = new FakeServer(path => path switch
        {
            "/api/join/challenge" => (200, """{"challenge":"abc"}"""),
            "/api/join" => (202, Waiting(1, "Position 2")),
            _ => ++asked switch
            {
                1 => (202, Waiting(2, "Position 1")),
                2 or 3 => (202, Waiting(3, "", 7)),
                _ => (200, """{"ok":true,"message":"OK","relayAddress":"127.0.0.1:1","roomCode":"","motd":"","serverName":"T","sessionToken":"s"}"""),
            },
        }, bodies);
        var door = new JoinDoor();
        var seen = new List<string>();
        door.Changed += w =>
        {
            seen.Add($"{w.Message}/{w.CardId}");
            if (w.CardId == 7 && seen.Count == 3) door.Answer(7, new JsonObject { ["code"] = "1234" });
        };
        JoinServerResult res = await Join(srv, door);
        Assert.True(res.Ok);
        Assert.NotNull(res.SessionKeySeed);
        Assert.Equal(["Position 2/0", "Position 1/0", "/7", "/7"], seen);
        Assert.True(JsonDocument.Parse(bodies[0]).RootElement.GetProperty("canWait").GetBoolean());
        JsonElement[] waits = [.. bodies.Skip(1).Select(b => JsonDocument.Parse(b).RootElement)];
        Assert.All(waits, w => Assert.Equal("t1", w.GetProperty("ticket").GetString()));
        Assert.Equal([1, 2, 3, 3], waits.Select(w => w.GetProperty("seen").GetInt32()));
        Assert.Equal([0, 0, 7, 0], waits.Select(w => w.GetProperty("cardId").GetInt32()));
        Assert.Equal("1234", waits[2].GetProperty("answer").GetProperty("code").GetString());
    }

    [Fact]
    public async Task GivingUp_IsToldToTheServer_AndARefusalShowsItsReason()
    {
        var bodies = new List<string>();
        await using (var srv = new FakeServer(path => path == "/api/join/challenge" ? (200, """{"challenge":"abc"}""") : (202, Waiting(1, "Queue")), bodies))
        {
            var door = new JoinDoor();
            door.Changed += _ => door.GiveUp();
            Assert.Equal("gave_up", (await Join(srv, door)).Code);
            Assert.True(JsonDocument.Parse(bodies[^1]).RootElement.GetProperty("giveUp").GetBoolean());
        }
        await using var no = new FakeServer(path => path switch
        {
            "/api/join/challenge" => (200, """{"challenge":"abc"}"""),
            "/api/join" => (202, Waiting(1, "")),
            _ => (403, """{"ok":false,"code":"refused_by_resource","message":"Not on the list"}"""),
        }, []);
        JoinServerResult res = await Join(no, new JoinDoor());
        Assert.Equal((false, "Not on the list"), (res.Ok, res.Message));
    }

    private static void OnScreenThread(Action test)
    {
        Exception? wrong = null;
        var t = new Thread(() => { try { test(); } catch (Exception ex) { wrong = ex; } });
        t.SetApartmentState(ApartmentState.STA);
        t.Start();
        t.Join();
        if (wrong is not null) throw new InvalidOperationException(wrong.Message, wrong);
    }

    private static IEnumerable<T> All<T>(DependencyObject root) where T : DependencyObject =>
        LogicalTreeHelper.GetChildren(root).OfType<DependencyObject>().SelectMany(c => All<T>(c)).Concat(root is T one ? [one] : []);
    private static void Press(FrameworkElement root, string title) => All<Button>(root).Single(b => (string)b.Content == title).RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
    private static CardView View() => new(_ => Brushes.Gray, _ => null);

    [Fact]
    public void Card_CollectsEachField_ChecksThem_AndSaysWhichButtonItWas() => OnScreenThread(() =>
    {
        CardView view = View();
        var sent = new List<JsonObject>();
        view.Submitted += sent.Add;
        FrameworkElement card = view.Draw("""
            {"type":"AdaptiveCard","body":[
              {"type":"TextBlock","text":"This is **private**, see [rules](https://example.com/r)","size":"large"},
              {"type":"Input.Text","id":"name","label":"Name","isRequired":true},
              {"type":"Input.Text","id":"pass","style":"password","value":"p"},
              {"type":"Input.Number","id":"age","min":18,"max":99,"value":7},
              {"type":"Input.Toggle","id":"ok","title":"Agree","valueOn":"yes","valueOff":"no"},
              {"type":"Input.ChoiceSet","id":"job","value":"b","choices":[{"title":"A","value":"a"},{"title":"B","value":"b"}]},
              {"type":"Input.ChoiceSet","id":"many","isMultiSelect":true,"value":"x,z","choices":[{"title":"X","value":"x"},{"title":"Y","value":"y"},{"title":"Z","value":"z"}]},
              {"type":"Input.Date","id":"day","value":"2026-11-19"},
              {"type":"Input.Time","id":"hour","value":"09:30"},
              {"type":"Media","fallback":{"type":"TextBlock","text":"instead","isVisible":false,"id":"hid"}},
              {"type":"Input.Text","id":"secret","isRequired":true,"isVisible":false}],
             "actions":[{"type":"Action.Submit","id":"enter","title":"Come in","data":{"from":"card","name":"mine"}},
                        {"type":"Action.ToggleVisibility","title":"More","targetElements":["hid"]},
                        {"type":"Action.ShowCard","title":"Other","card":{"body":[],"actions":[{"type":"Action.Submit","id":"skip","title":"Skip","associatedInputs":"none","data":{"n":1}}]}}]}
            """);
        Press(card, "Come in");
        Assert.Empty(sent);
        Assert.Equal(2, All<TextBlock>(card).Count(t => t.Visibility == Visibility.Visible && t.Text is "This field is required." or "It has to be between 18 and 99."));
        TextBox[] boxes = [.. All<TextBox>(card)];
        boxes[0].Text = "Ana";
        boxes[1].Text = "20";
        All<CheckBox>(card).First().IsChecked = true;
        Press(card, "Come in");
        Assert.Equal("""{"from":"card","name":"Ana","pass":"p","age":"20","ok":"yes","job":"b","many":"x,z","day":"2026-11-19","hour":"09:30","secret":"","submitId":"enter"}""", sent.Single().ToJsonString());

        TextBlock hidden = All<TextBlock>(card).Single(t => t.Inlines.OfType<Run>().Any(r => r.Text == "instead"));
        Assert.Equal(Visibility.Collapsed, hidden.Visibility);
        Press(card, "More");
        Assert.Equal(Visibility.Visible, hidden.Visibility);
        Press(card, "Skip");
        Assert.Equal("""{"n":1,"submitId":"skip"}""", sent[^1].ToJsonString());
    });

    [Fact]
    public void Card_OpensOnlyWebPages_AndReadsNothingFromTheDisk_AndABadOneDoesNotBreakAnything() => OnScreenThread(() =>
    {
        CardView view = View();
        var links = new List<string>();
        view.LinkAsked += links.Add;
        FrameworkElement card = view.Draw("""
            {"body":[{"type":"TextBlock","text":"[bad](file:///C:/Windows/notepad.exe) [run](ms-settings:x) [good](https://example.com/a)"}],
             "actions":[{"type":"Action.OpenUrl","title":"Exe","url":"C:\\Windows\\notepad.exe"},{"type":"Action.OpenUrl","title":"File","url":"file:///C:/x"},{"type":"Action.OpenUrl","title":"Web","url":"https://example.com/b"}]}
            """);
        Assert.Single(All<Hyperlink>(card));
        foreach (string title in new[] { "Exe", "File", "Web" }) Press(card, title);
        Assert.Equal(["https://example.com/b"], links);
        foreach (string url in new[] { @"C:\Windows\Web\x.png", "file:///C:/x.png", @"\\host\share\x.png", "http://example.com/x.png", "data:text/html;base64,AAAA", "data:image/png;base64,%%%" }) Assert.Null(CardView.Load(url));
        Assert.NotNull(CardView.Load("data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg=="));

        string deep = string.Concat(Enumerable.Repeat("""{"type":"Container","items":[""", 28)) + """{"type":"TextBlock","text":"deep"}""" + string.Concat(Enumerable.Repeat("]}", 28));
        foreach (string bad in new[] { "", "[]", "{", "null", """{"body":5,"actions":{"a":1}}""", """{"body":[{"type":"Image","url":7,"width":"-9px"},{"type":"ColumnSet","columns":[{"width":-1},{"width":"x"}]},{"type":"Table","rows":[{"cells":[{}]}]},{"type":5}]}""", $$"""{"body":[{{deep}}]}""" })
            Assert.NotNull(View().Draw(bad));
    });
}
