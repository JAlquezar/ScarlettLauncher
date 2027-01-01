using System.IO;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>What is looked at before the game starts: its build, stray copies of the plugin and WebView2.</summary>
public sealed class BeforePlayTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("scarlett-before-").FullName;

    public void Dispose() => Directory.Delete(_dir, recursive: true);

    private static RunnerProfile Larp => RunnerCatalog.BuiltInRunners().First(r => r.ExeRelativePath.StartsWith("bin", StringComparison.OrdinalIgnoreCase));

    private AppConfig Config()
    {
        var config = new AppConfig { GameDir = Path.Combine(_dir, "game"), RunnerDir = Path.Combine(_dir, "runners") };
        Directory.CreateDirectory(config.GameDir);
        Directory.CreateDirectory(ScarlettNetBridge.ModsDirectory(Larp, config));
        return config;
    }

    private static string Put(params string[] parts)
    {
        string path = Path.Combine(parts);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, "x");
        return path;
    }

    /// <summary>A program with one section of 512 bytes, with the date and the size in memory that are asked for.</summary>
    private string Program(uint stamp, uint imageSize, int cut = 0)
    {
        var b = new byte[1024];
        void Put16(int at, ushort v) => BitConverter.TryWriteBytes(b.AsSpan(at), v);
        void Put32(int at, uint v) => BitConverter.TryWriteBytes(b.AsSpan(at), v);
        Put16(0, 0x5A4D); Put32(0x3C, 0x80); Put32(0x80, 0x4550);
        Put16(0x84, 0x8664); Put16(0x86, 1); Put32(0x88, stamp); Put16(0x94, 240); Put16(0x96, 0x22);
        const int optional = 0x98;
        Put16(optional, 0x20B); Put32(optional + 32, 0x1000); Put32(optional + 36, 0x200);
        Put32(optional + 56, imageSize); Put32(optional + 60, 0x200); Put16(optional + 68, 2); Put32(optional + 108, 16);
        const int section = optional + 240;
        ".text"u8.CopyTo(b.AsSpan(section)); Put32(section + 8, 0x200); Put32(section + 12, 0x1000); Put32(section + 16, 0x200); Put32(section + 20, 0x200);
        string path = Path.Combine(_dir, $"{Guid.NewGuid():N}.exe");
        File.WriteAllBytes(path, b[..^cut]);
        return path;
    }

    [Fact]
    public void TheBuildOfTheGame_IsKnownByItsHeaders()
    {
        Assert.Equal(GameBuildState.Expected, GameBuild.Read(Program(0x6AF783D4, 0x0B06D000)));
        Assert.Equal(GameBuildState.Other, GameBuild.Read(Program(0x6AF783D5, 0x0B06D000)));
        Assert.Equal(GameBuildState.Other, GameBuild.Read(Program(0x6AF783D4, 0x0B06E000)));
        Assert.Equal(GameBuildState.Incomplete, GameBuild.Read(Program(0x6AF783D4, 0x0B06D000, cut: 100)));
        Assert.Equal(GameBuildState.NotAProgram, GameBuild.Read(Put(_dir, "text.exe")));
        string empty = Path.Combine(_dir, "empty.exe");
        File.WriteAllBytes(empty, []);
        Assert.Equal(GameBuildState.NotAProgram, GameBuild.Read(empty));
        Assert.Equal(GameBuildState.Unreadable, GameBuild.Read(Path.Combine(_dir, "nothing.exe")));
    }

    [Fact]
    public void OnlyTheRightBuildHasNothingToExplain_AndTheOthersAreAWarning()
    {
        Assert.Null(GameBuild.Explain(GameBuildState.Expected));
        Assert.All(Enum.GetValues<GameBuildState>().Where(s => s != GameBuildState.Expected), s => Assert.DoesNotContain("str.", GameBuild.Explain(s)!));

        AppConfig config = Config();
        string exe = Path.Combine(config.GameDir, GameLocator.ExeName);
        File.Copy(Program(1, 0x1000), exe);
        Assert.Contains(PreflightValidator.Validate(config, Larp).GameChecks, c => !c.Passed && c.IsWarningOnly && c.Detail.Contains(GameBuild.Supported));
        File.Copy(Program(0x6AF783D4, 0x0B06D000), exe, overwrite: true);
        Assert.DoesNotContain(PreflightValidator.Validate(config, Larp).GameChecks, c => !c.Passed && c.Name == GameLocator.ExeName);
    }

    [Fact]
    public void CopiesOfThePlugin_AreFoundWhereAPortLoadsThem_AndNotInItsPlace()
    {
        AppConfig config = Config();
        string root = LarpInstaller.RunnerRootDir(Larp, config), local = Path.Combine(_dir, "local");
        Put(ScarlettNetBridge.PluginTargetPath(Larp, config));
        Put(root, "mods", "Menyoo.asi");
        Put(root, "mods", "ScarlettNet.asi.disabled");
        Assert.Empty(PluginCopies.Find(Larp, config, local));

        string[] strays =
        [
            Put(root, "mods", "ScarlettNet (1).asi"), Put(root, "ScarlettNet.asi"), Put(root, "bin", "mods", "ScarlettNet.asi"),
            Put(config.GameDir, "ScarlettNet.asi"), Put(config.GameDir, "mods", "scarlettnet.asi"), Put(local, "larp", "mods", "ScarlettNet.asi"),
        ];
        Assert.Equal(strays.Order(), PluginCopies.Find(Larp, config, local).Order());
        Assert.Contains(PreflightValidator.Validate(config, Larp).RunnerChecks, c => !c.Passed && c.IsWarningOnly && c.Detail.Contains("ScarlettNet (1).asi"));
        Assert.Equal(ReadinessStatus.Warn, PluginCopies.Check(Larp, config).Status);
    }

    [Fact]
    public void SettingCopiesAside_RenamesThem_AndSaysWhichOnesStayed()
    {
        AppConfig config = Config();
        string root = LarpInstaller.RunnerRootDir(Larp, config), local = Path.Combine(_dir, "local");
        string good = Put(ScarlettNetBridge.PluginTargetPath(Larp, config));
        string loose = Put(root, "ScarlettNet.asi"), busy = Put(config.GameDir, "ScarlettNet.asi");
        Put(root, "ScarlettNet.asi.disabled");
        using (File.Open(busy, FileMode.Open, FileAccess.Read, FileShare.None))
            Assert.Equal([busy], PluginCopies.SetAside(PluginCopies.Find(Larp, config, local)));
        Assert.True(File.Exists(good));
        Assert.False(File.Exists(loose));
        Assert.True(File.Exists(loose + ".disabled") && File.Exists(loose + ".2.disabled"));
        Assert.Equal([busy], PluginCopies.Find(Larp, config, local));
    }

    [Fact]
    public void TheInstallerOfWebView2_IsOnlyOpenedWithTheSignatureOfMicrosoft()
    {
        string signed = Path.Combine(Path.GetDirectoryName(typeof(object).Assembly.Location)!, "coreclr.dll");
        Assert.True(WebView2Installer.IsFromMicrosoft(signed));

        byte[] bytes = File.ReadAllBytes(signed);
        bytes[bytes.Length / 2] ^= 1;
        string changed = Path.Combine(_dir, "changed.dll");
        File.WriteAllBytes(changed, bytes);
        Assert.False(WebView2Installer.IsFromMicrosoft(changed));
        Assert.False(WebView2Installer.IsFromMicrosoft(Program(1, 0x1000)));
        Assert.False(WebView2Installer.IsFromMicrosoft(Path.Combine(_dir, "nothing.exe")));
    }
}
