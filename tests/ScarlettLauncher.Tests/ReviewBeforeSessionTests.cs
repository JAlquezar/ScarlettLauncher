using System.IO;
using System.Net;
using System.Net.Sockets;
using ScarlettLauncher;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

public sealed class ReviewBeforeSessionTests : IDisposable
{
    private readonly string _dir = Directory.CreateDirectory(Path.Combine(Path.GetTempPath(), $"sl-review-{Guid.NewGuid():N}")).FullName;

    public void Dispose() => Directory.Delete(_dir, recursive: true);

    [Fact]
    public void Settings_SurviveAFileCutInHalf()
    {
        string path = Path.Combine(_dir, "config.json");
        ConfigStore.Write(path, """{"Profile":{"PlayerId":"me"}}""");
        ConfigStore.Write(path, """{"Profile":{"PlayerId":"me","Nickname":"Two"}}""");
        Assert.Equal("Two", ConfigStore.Read(path)!.Profile.Nickname);
        File.WriteAllText(path, """{"Profile":{"Pla""");
        Assert.Null(ConfigStore.Read(path));
        Assert.Equal("me", ConfigStore.Read(path + ".bak")!.Profile.PlayerId);
        // A broken one does not replace the good copy.
        ConfigStore.Write(path, """{"Profile":{"PlayerId":"new"}}""");
        Assert.Equal("me", ConfigStore.Read(path + ".bak")!.Profile.PlayerId);
        Assert.Empty(Directory.GetFiles(_dir, "*.tmp"));
    }

    /// <summary>The plugin deletes the session file when the player picks Disconnect in the menu of the game.</summary>
    [Fact]
    public async Task SessionMonitor_NoticesThatThePlayerLeftFromTheGame()
    {
        string file = Path.Combine(_dir, "scarlett_session.json");
        File.WriteAllText(file, "{}");
        int left = 0;
        using var monitor = new LiveSessionMonitor { PollInterval = TimeSpan.FromMilliseconds(20) };
        monitor.LeftFromGame += () => Interlocked.Increment(ref left);
        monitor.Start("http://127.0.0.1:9", "token", "Test", file);
        await Task.Delay(300);
        Assert.Equal(0, left);
        Assert.True(monitor.IsActive);

        File.Delete(file);
        for (int i = 0; i < 250 && Volatile.Read(ref left) == 0; i++) await Task.Delay(20);
        Assert.Equal(1, left);
        Assert.False(monitor.IsActive);
    }

    /// <summary>A server that is stuck accepts the connection and says nothing. HttpClient gives up with the same exception as a cancellation.</summary>
    [Fact]
    public async Task SessionMonitor_KeepsWatching_WhenTheServerDoesNotAnswer()
    {
        string file = Path.Combine(_dir, "scarlett_session.json");
        File.WriteAllText(file, "{}");
        var listener = new TcpListener(IPAddress.Loopback, 0);
        listener.Start();
        var asked = new List<TcpClient>();
        int left = 0;
        try
        {
            using var monitor = new LiveSessionMonitor { PollInterval = TimeSpan.FromMilliseconds(20) };
            monitor.LeftFromGame += () => Interlocked.Increment(ref left);
            monitor.Start($"http://127.0.0.1:{((IPEndPoint)listener.LocalEndpoint).Port}", "token", "Test", file);
            asked.Add(await listener.AcceptTcpClientAsync().WaitAsync(TimeSpan.FromSeconds(10)));
            asked.Add(await listener.AcceptTcpClientAsync().WaitAsync(TimeSpan.FromSeconds(15)));  // it asks again after it gave up
            Assert.True(monitor.IsActive);

            // And while it waits for an answer, it sees that the player left. It takes less than what a question may take.
            var clock = System.Diagnostics.Stopwatch.StartNew();
            File.Delete(file);
            while (Volatile.Read(ref left) == 0 && clock.Elapsed < TimeSpan.FromSeconds(3)) await Task.Delay(20);
            Assert.Equal(1, left);
            Assert.False(monitor.IsActive);
        }
        finally
        {
            foreach (TcpClient c in asked) c.Dispose();
            listener.Stop();
        }
    }

    [Fact]
    public void LogFile_KeepsEverything_RotatesAndHidesTokens()
    {
        var log = new LauncherLogFile(Path.Combine(_dir, "sub", "launcher.log"), mostBytes: 200);
        Assert.True(log.Append("first\r\n"));
        using (new FileStream(log.FilePath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            Assert.True(log.Append("""{"sessionToken":"abcdef123456"}""" + "\r\n"));
        string text = File.ReadAllText(log.FilePath);
        Assert.StartsWith("first", text);
        Assert.DoesNotContain("abcdef123456", text);
        Assert.True(log.Append(new string('x', 300)));
        Assert.True(log.Append("after"));
        Assert.Equal("after", File.ReadAllText(log.FilePath));
        Assert.StartsWith("first", File.ReadAllText(log.OlderPath));
        using (new FileStream(log.FilePath, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
            Assert.False(log.Append("nobody can write now"));
    }

    [Fact]
    public void Plugin_IsUpdatedBeforePlaying_OnlyWhereThereWasOne()
    {
        var config = new AppConfig { RunnerDir = _dir };
        RunnerProfile runner = RunnerCatalog.BuiltInRunners()[0];
        string target = ScarlettNetBridge.PluginTargetPath(runner, config);
        Assert.False(ScarlettNetBridge.RefreshPlugin(runner, config));
        Assert.False(File.Exists(target));

        Directory.CreateDirectory(Path.GetDirectoryName(target)!);
        File.WriteAllText(target, "old");
        if (ScarlettNetBridge.FindBundledPluginPath() is not { } bundled) return;
        Assert.True(ScarlettNetBridge.RefreshPlugin(runner, config));
        Assert.Equal(new FileInfo(bundled).Length, new FileInfo(target).Length);
        Assert.False(ScarlettNetBridge.RefreshPlugin(runner, config));
        Assert.False(File.Exists(ScarlettNetBridge.MpMarkerPath(runner, config)));
    }
}
