using System.IO;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>Two games in one PC: the second launcher is another player, with a copy of the port of the first.</summary>
public sealed class SecondGameTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("scarlett-second-").FullName;

    public void Dispose() => Directory.Delete(_dir, recursive: true);

    private static RunnerProfile Vodka => RunnerCatalog.BuiltInRunners().First(r => r.Id == "vodka-nvidia");

    private string Put(string text, params string[] parts)
    {
        string path = Path.Combine([_dir, .. parts]);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, text);
        return path;
    }

    private AppConfig First()
    {
        var first = new AppConfig { GameDir = Path.Combine(_dir, "game"), RunnerDir = Path.Combine(_dir, "ports"), ActiveRunnerId = Vodka.Id };
        first.Profile.PlayerId = "first";
        first.Profile.Nickname = "Ana";
        string port = Path.GetFileName(PortFolders.Own(Vodka, first));
        Put("v1", "ports", port, Vodka.ExeRelativePath);
        Put("d", "ports", port, "dlss", "nvngx.dll");
        Put("mine", "ports", port, "mods", "trainer.asi");
        Put("save", "ports", port, "data", "save");
        Put("shader", "ports", port, "cache", "one");
        Put("x", "ports", port, "data-online", "a", "b");
        return first;
    }

    [Theory]
    [InlineData("", "")]
    [InlineData("--tour", "")]
    [InlineData("--profile", "")]
    [InlineData("--profile second", "second")]
    [InlineData("--tour --PROFILE Dos", "dos")]
    [InlineData(@"--profile ..\..\x", "x")]
    public void TheArgument_SaysWho(string line, string name) =>
        Assert.Equal(name, LauncherProfile.Read(line.Split(' ', StringSplitOptions.RemoveEmptyEntries)));

    [Fact]
    public void TheSecondPlayer_IsSomebodyElse()
    {
        AppConfig first = First();
        first.ServerKeys["a:1"] = "key";
        AppConfig second = SecondGame.Start(first);

        Assert.NotEqual("first", second.Profile.PlayerId);
        Assert.Equal("Ana_2", second.Profile.Nickname);
        Assert.Equal("key", second.ServerKeys["a:1"]);
        Assert.Equal("windowed", second.DisplayMode);
        Assert.False(second.AutoCheckLauncherUpdates);
        Assert.Equal(("first", "Ana"), (first.Profile.PlayerId, first.Profile.Nickname));
        Assert.NotEqual(LauncherProfile.DirOf(""), LauncherProfile.DirOf(LauncherProfile.Second));
    }

    [Fact]
    public void ThePort_IsCopiedWithoutWhatIsOfTheFirst_AndTheShadersAreShared()
    {
        AppConfig first = First(), second = SecondGame.Start(first);
        string mine = Path.Combine(_dir, "profile");
        Assert.Equal("", SecondGame.Follow(second, first, mine));
        Assert.True(SecondGame.CopyPort(second, first) > 0);

        string root = PortFolders.Root(Vodka, second);
        Assert.StartsWith(mine, root);
        Assert.True(File.Exists(LarpInstaller.ExePath(Vodka, second)));
        Assert.True(File.Exists(Path.Combine(root, "dlss", "nvngx.dll")));
        Assert.Empty(Directory.GetFileSystemEntries(Path.Combine(root, "mods")));
        Assert.Empty(Directory.GetFileSystemEntries(Path.Combine(root, "data")));
        Assert.False(Directory.Exists(Path.Combine(root, "data-online")));
        Assert.Equal(PortFolders.Cache(Vodka, first), PortFolders.Cache(Vodka, second));
        Assert.NotEqual(ScarlettNetBridge.SessionFilePath(Vodka, first), ScarlettNetBridge.SessionFilePath(Vodka, second));
        Assert.StartsWith(mine, OnlineSaveProfileService.IsolatedDataDir(Vodka, second, "a:1"));

        var info = LarpRunner.BuildStartInfo(second, Vodka, Put("game", "game", GameLocator.ExeName));
        Assert.Equal(PortFolders.Cache(Vodka, first), info.Environment["LARP_CACHE_DIR"]);
        Assert.Equal(Path.Combine(root, "data"), info.Environment["LARP_DATA_DIR"]);
        Assert.Equal("1", info.Environment["LARP_LAZY_PIPELINES"]);
    }

    [Fact]
    public void TheCopy_FollowsTheOriginal_AndKeepsWhatIsOfTheSecond()
    {
        AppConfig first = First(), second = SecondGame.Start(first);
        SecondGame.Follow(second, first, Path.Combine(_dir, "profile"));
        SecondGame.CopyPort(second, first);
        Assert.Equal(0, SecondGame.CopyPort(second, first));

        string from = PortFolders.Root(Vodka, first), to = PortFolders.Root(Vodka, second);
        File.WriteAllText(Path.Combine(to, "mods", "ScarlettNet.asi"), "plugin");
        File.WriteAllText(Path.Combine(from, Vodka.ExeRelativePath), "version 2");
        File.Delete(Path.Combine(from, "dlss", "nvngx.dll"));
        SecondGame.CopyPort(second, first);

        Assert.Equal("version 2", File.ReadAllText(LarpInstaller.ExePath(Vodka, second)));
        Assert.False(File.Exists(Path.Combine(to, "dlss", "nvngx.dll")));
        Assert.True(File.Exists(Path.Combine(to, "mods", "ScarlettNet.asi")));
        Assert.True(File.Exists(Path.Combine(from, "mods", "trainer.asi")));
    }

    [Fact]
    public void APortThatIsNotThere_OrThatHasOneFolderOfMods_IsSaid()
    {
        var empty = new AppConfig { RunnerDir = Path.Combine(_dir, "none"), ActiveRunnerId = Vodka.Id };
        Assert.NotEqual("", SecondGame.Follow(SecondGame.Start(empty), empty, _dir));

        RunnerProfile fixedFolder = RunnerCatalog.BuiltInRunners().First(r => r.ModsOnlyInLocal);
        AppConfig first = First();
        first.ActiveRunnerId = fixedFolder.Id;
        string exe = Put("v", "elsewhere", "victory.exe");
        first.PortPlaces[fixedFolder.Id] = new PortPlace { Root = Path.GetDirectoryName(exe)!, Exe = exe };
        Assert.Contains(fixedFolder.Name, SecondGame.Follow(SecondGame.Start(first), first, _dir));
    }
}
