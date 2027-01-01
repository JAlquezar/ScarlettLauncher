using System.IO;
using System.IO.Compression;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>What the plugin leaves written when the game closes by itself, and how the player is told about it.</summary>
public sealed class PluginFallTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("scarlett-falls-").FullName;

    public void Dispose() => Directory.Delete(_dir, recursive: true);

    private const string Fault =
        "[crash] 2027-01-01T10:00:00Z v=v2.49.0 kind=fault pid=10 thread=4 of=game code=0xC0000005 at=game+0x1D64C00 read=0x8 phase=playing up=600 frame=12 players=2 cars=40 people=60 copies=5/6\r\n" +
        "[crash] inside=0x04A9EE20:SetVehicleBodyHealth args=0x1,0x2\r\n[crash] calls=0x04A9EE20:SetVehicleBodyHealth\r\n[crash] registers rax=0x0\r\n[crash] #0 game+0x1D64C00\r\n[crash] end\r\n";
    private const string Stopped =
        "[crash] 2027-01-01T11:00:00Z v=v2.49.0 kind=stopped pid=10 thread=4 of=game phase=playing up=600 frame=20100\r\n[crash] calls=\r\n[crash] gate=77\r\n" +
        "[crash] #0 ntdll.dll+0x9F2A4\r\n[crash] thread=77 has the lock\r\n[crash] #0 game+0x10\r\n[crash] end\r\n";
    private const string Watchdog =
        "[crash] 2027-01-01T11:00:10Z v=v2.49.0 kind=hang pid=10 thread=9 code=0x80000003 at=game+0x2215C35 phase=playing up=610 frame=30200\r\n[crash] #0 game+0x2215C35\r\n[crash] end\r\n";

    [Fact]
    public void ReadsTheLastFallAndSkipsAGameThatWentOn()
    {
        PluginFall fall = Assert.IsType<PluginFall>(PluginFallLog.Parse(Stopped + "[crash] went on\r\n" + Fault));
        Assert.Equal(("fault", "0xC0000005", "game+0x1D64C00", "playing", "SetVehicleBodyHealth"), (fall.Kind, fall.Code, fall.Place, fall.Phase, fall.Inside));
        Assert.Equal(new DateTime(2027, 1, 1, 10, 0, 0, DateTimeKind.Utc), fall.AtUtc);
        Assert.Null(PluginFallLog.Parse(Fault + Stopped + "[crash] went on\r\n"));
        Assert.NotNull(PluginFallLog.Parse(Fault + "[crash] told\r\n"));  // told to the server: the player still has to know
        Assert.Null(PluginFallLog.Parse("nothing of this"));
    }

    [Fact]
    public void AGameThatWasWaitingForALockIsNotCalledAHeavyLoad()
    {
        PluginFall fall = Assert.IsType<PluginFall>(PluginFallLog.Parse(Stopped + Watchdog));
        Assert.True(fall.Hung && fall.WaitsForAnother);
        Assert.Equal("ntdll.dll+0x9F2A4", fall.Place);  // where the game was, not its watchdog

        var exit = new RunnerExitInfo(-2147483645, false, false);
        string crashes = Path.Combine(_dir, "data", "7952987A");
        Directory.CreateDirectory(crashes);
        File.WriteAllText(Path.Combine(crashes, "crashes.log"), "#0 larp-image-b99f876b74d4a77f.dll+0x2215c35\n");
        DiagnosticResult known = ErrorDiagnostics.Diagnose(exit, [], _dir, fall), unknown = ErrorDiagnostics.Diagnose(exit, [], _dir);
        Assert.Equal(DiagnosticSeverity.Error, known.Severity);
        Assert.Contains(fall.Place, known.Explanation);
        Assert.Equal(DiagnosticSeverity.Warning, unknown.Severity);

        PluginFall loading = Assert.IsType<PluginFall>(PluginFallLog.Parse((Stopped + Watchdog).Replace("phase=playing", "phase=loading")));
        Assert.Equal(DiagnosticSeverity.Warning, ErrorDiagnostics.Diagnose(exit, [], _dir, loading).Severity);
    }

    [Fact]
    public void AFallIsToldInOneSentenceWithWhatTheGameWasDoing()
    {
        PluginFall fall = Assert.IsType<PluginFall>(PluginFallLog.Parse(Fault));
        DiagnosticResult said = ErrorDiagnostics.Diagnose(new RunnerExitInfo(-1073741819, false, false), [], _dir, fall);
        Assert.Contains("SetVehicleBodyHealth", said.Explanation);
        Assert.DoesNotContain("str.fall", said.Title + said.Explanation + said.ActionSteps);
        Assert.DoesNotContain("{", said.Explanation);
        foreach (string place in new[] { "ScarlettNet.asi+0x1", "nvwgf2umx.dll+0x1", "game+0x1" })
            Assert.DoesNotContain("str.fall", PluginFallLog.Explain(fall with { Place = place, Inside = "" }).Explanation);
        Assert.Equal(DiagnosticSeverity.Success, ErrorDiagnostics.Diagnose(new RunnerExitInfo(0, false, false), [], _dir, fall).Severity);
        Assert.Equal(DiagnosticSeverity.Info, ErrorDiagnostics.Diagnose(new RunnerExitInfo(1, true, false), [], _dir, fall).Severity);
    }

    [Fact]
    public void AFallOfAnotherDayIsNotBlamed()
    {
        File.WriteAllText(Path.Combine(_dir, PluginFallLog.FileName), Fault);
        Assert.NotNull(PluginFallLog.Last(_dir, new DateTime(2027, 1, 1, 9, 59, 0, DateTimeKind.Utc)));
        Assert.Null(PluginFallLog.Last(_dir, new DateTime(2027, 1, 1, 10, 1, 0, DateTimeKind.Utc)));
        Assert.Null(PluginFallLog.Last(Path.Combine(_dir, "none"), DateTime.MinValue));
    }

    [Fact]
    public void TheZipCarriesTheFallsAndTheReportsOfThePlayer()
    {
        string mods = Path.Combine(_dir, "Vodka", "mods"), report = Path.Combine(mods, "scarlett_bugs", "20270101-100000");
        Directory.CreateDirectory(report);
        File.WriteAllText(Path.Combine(mods, PluginFallLog.FileName), Fault);
        File.WriteAllText(Path.Combine(report, "report.txt"), "the car does not turn\r\n\r\nplace=1, 2, 3\r\n");
        File.WriteAllText(Path.Combine(report, "scarlett_net.log"), "Bearer SECRET-OF-THE-REPORT\n");
        File.WriteAllText(Path.Combine(report, "other.key"), "not ours");

        SessionLogExportResult res = DiagnosticLogExporter.ExportSessionLogsZip(
            new AppConfig { RunnerDir = _dir }, null, outputDir: Path.Combine(_dir, "out"), runnerRootOverride: Path.Combine(_dir, "Vodka"));
        Assert.True(res.Ok, res.Message);
        using ZipArchive zip = ZipFile.OpenRead(res.ZipPath);
        string Read(string name) { using var r = new StreamReader(zip.GetEntry(name)!.Open()); return r.ReadToEnd(); }
        Assert.Contains("SetVehicleBodyHealth", Read("mods/ScarlettNet_crashes.log"));
        Assert.Contains("the car does not turn", Read("mods/scarlett_bugs/20270101-100000/report.txt"));
        Assert.DoesNotContain("SECRET-OF-THE-REPORT", Read("mods/scarlett_bugs/20270101-100000/scarlett_net.log"));
        Assert.DoesNotContain(zip.Entries, e => e.Name == "other.key");
    }
}
