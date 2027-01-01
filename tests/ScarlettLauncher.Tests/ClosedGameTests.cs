// SPDX-License-Identifier: Apache-2.0
using System.Diagnostics;
using System.IO;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>The game that the launcher closes did not fall: the plugin finds it written the next time.</summary>
public sealed class ClosedGameTests : IDisposable
{
    private readonly string _folder = Directory.CreateTempSubdirectory("scarlett-closed-").FullName;

    public void Dispose() => Directory.Delete(_folder, recursive: true);

    [Fact]
    public void TheFile_HasTheNameThatThePluginLooksFor()
    {
        string? at = AppContext.BaseDirectory;
        while (at is not null && !File.Exists(Path.Combine(at, "native", "ScarlettNet", "Trial.h"))) at = Path.GetDirectoryName(at);
        Assert.NotNull(at);
        Assert.Contains($"kClosedFile = L\"{LarpRunner.ClosedFile}\"", File.ReadAllText(Path.Combine(at, "native", "ScarlettNet", "Trial.h")));
    }

    [Fact]
    public void WithoutAFolderOfPlugins_NothingIsWritten()
    {
        string missing = Path.Combine(_folder, "nothing");
        Assert.Null(LarpRunner.TellThePlugin(null));
        Assert.Null(LarpRunner.TellThePlugin(missing));
        Assert.False(Directory.Exists(missing));
    }

    [Fact]
    public async Task StoppedFromTheLauncher_ItIsWritten_AndNotWhenItEndsByItself()
    {
        string csc = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), @"Microsoft.NET\Framework64\v4.0.30319\csc.exe");
        if (!File.Exists(csc)) return;

        string code = Path.Combine(_folder, "game.cs"), exe = Path.Combine(_folder, "Larp", "bin", "larp.exe"), game = Path.Combine(_folder, GameLocator.ExeName);
        string stays = Path.Combine(_folder, "stays.txt");
        Directory.CreateDirectory(Path.GetDirectoryName(exe)!);
        File.WriteAllText(game, "");
        File.WriteAllText(stays, "");
        File.WriteAllText(code, "class P { static void Main() { System.Console.WriteLine(\"up\"); if (System.IO.File.Exists(@\"" + stays + "\")) System.Threading.Thread.Sleep(60000); } }");
        using (Process compile = Process.Start(new ProcessStartInfo(csc, $"/nologo /out:\"{exe}\" \"{code}\"") { UseShellExecute = false, CreateNoWindow = true })!)
        {
            await compile.WaitForExitAsync();
            Assert.Equal(0, compile.ExitCode);
        }

        var config = new AppConfig { RunnerDir = _folder, GameDir = _folder };
        var port = new RunnerProfile { Id = "larpcity-nvidia", Name = "LarpCity", Subfolder = "Larp", ExeRelativePath = @"bin\larp.exe", LaunchKind = "larp" };
        string mods = PortFolders.Mods(port, config), closed = Path.Combine(mods, LarpRunner.ClosedFile);
        Directory.CreateDirectory(mods);

        Assert.True((await Run(stop: true)).StoppedByUser);
        Assert.True(File.Exists(closed));

        File.Delete(closed);
        File.Delete(stays);
        Assert.False((await Run(stop: false)).StoppedByUser);
        Assert.False(File.Exists(closed));

        async Task<RunnerExitInfo> Run(bool stop)
        {
            var up = new TaskCompletionSource();
            var exited = new TaskCompletionSource<RunnerExitInfo>();
            using var runner = new LarpRunner();
            runner.Line += line => { if (line == "up") up.TrySetResult(); };
            runner.Exited += info => exited.TrySetResult(info);
            runner.Start(config, port, game);
            await up.Task.WaitAsync(TimeSpan.FromSeconds(30));
            if (stop) runner.Stop();
            return await exited.Task.WaitAsync(TimeSpan.FromSeconds(30));
        }
    }
}
