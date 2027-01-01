using ScarlettLauncher.Services;
using ScarlettLauncher.Services.InGame;
using Xunit;

namespace ScarlettLauncher.Tests;

public sealed class HubNewsTests
{
    [Fact]
    public void News_AreReadInTheLanguageOfThePlayer_OrInEnglish()
    {
        List<NewsItem> all = HubNews.Parse("""
            {"ok":true,"notice":"","news":[
              {"id":"a","date":"2027-01-01","title":{"en":"Hello","es":"Hola"},"text":{"en":"How are you","es":"Qué tal"},"url":"https://github.com/JAlquezar"},
              {"id":"b","date":"yesterday","title":{"en":"Two"},"url":"file:///c:/windows/system32/calc.exe"},
              {"id":"c","date":"2027-01-01","title":{"es":"Sin inglés"}}, null, {"id":"d"}]}
            """);
        Assert.Equal(["a", "b"], all.Select(n => n.Id));
        Assert.Equal(new NewsLine("a", "2027-01-01", "Hola", "Qué tal", "https://github.com/JAlquezar"), HubNews.In(all, "es")[0]);
        Assert.Equal("Hello", HubNews.In(all, "pt")[0].Title);
        Assert.Equal(new NewsLine("b", "", "Two", "", ""), HubNews.In(all, "es")[1]);  // neither a date that is not one, nor a program of this PC
    }

    [Fact]
    public void TheNoticeOfTheHub_GoesFirst_AndThereAreNeverMoreThanFive()
    {
        string many = string.Join(",", Enumerable.Range(1, 9).Select(i => $$$"""{"id":"{{{i}}}","date":"2027-01-01","title":{"en":"{{{new string('x', 400)}}}"}}"""));
        List<NewsItem> all = HubNews.Parse($$"""{"notice":" The hub stops tonight ","news":[{{many}}]}""");
        Assert.Equal(["notice", "1", "2", "3", "4"], all.Select(n => n.Id));
        Assert.Equal("The hub stops tonight", HubNews.In(all, "es")[0].Title);
        Assert.Equal(HubNews.MaxTitle, HubNews.In(all, "es")[1].Title.Length);
        Assert.Empty(HubNews.Parse("{}"));
        Assert.Empty(HubNews.Parse("null"));
    }

    [Fact]
    public void TheServersThatFillUp_GoFirst_AndTheGameKnowsIt()
    {
        ServerEndpoint[] all = [new() { Id = "a", Name = "A", Address = "a:1", PlayersOnline = 90 }, new() { Id = "b", Name = "B", Address = "b:1", PlayersOnline = 9, Gained = 7 }, new() { Id = "c", Name = "C", Address = "c:1", PlayersOnline = 20, Gained = 3 }];
        var config = new AppConfig();
        Assert.Equal(["b", "c", "a"], ServerBrowserTools.FilterAndSort(all, config, new Dictionary<string, ServerProbeResult>(), "all", "rising", "", false, "").Select(s => s.Id));
        Assert.Equal([0, 7, 3], ServerRows.Of(all, config, new Dictionary<string, ServerProbeResult>()).Select(r => r.Gained));
    }
}
