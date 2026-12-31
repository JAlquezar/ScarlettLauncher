using System.IO;
using System.IO.Compression;
using System.Net.Http;

namespace ScarlettLauncher.Services;

public sealed record RuntimeComponentStatus(
    string Id,
    string Title,
    string Description,
    string RelativePath,
    bool IsInstalled,
    bool IsRequired,
    long InstalledBytes,
    string ExpectedFilePath);

internal sealed record RuntimeComponentSpec(
    string Id,
    string Title,
    string Description,
    string PrimaryRelPath,
    bool IsRequiredForRootLayout,
    string[] ArchivesOrUrls,
    (string ZipEntrySuffix, string TargetRelPath)[] ZipMappings,
    bool VerifyPeHeader = true);

/// <summary>
/// Inspects and installs official verified GPU/DX12 runtime components (Agility SDK, SDL3,
/// NVIDIA DLSS/RR/Streamline, MFG-Unlocker, AMD FSR, Intel XeSS) directly into the active port's
/// isolated directory.
/// </summary>
public static class RuntimeComponentsService
{
    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromMinutes(10) };

    static RuntimeComponentsService()
    {
        string ver = typeof(RuntimeComponentsService).Assembly.GetName().Version?.ToString(3) ?? "1.10.0";
        Http.DefaultRequestHeaders.UserAgent.ParseAdd($"ScarlettLauncher/{ver}");
    }

    private const string DlssBase = "https://github.com/NVIDIA/DLSS/raw/9981c6350dc58c0ce21f024fd65e31e851c31689/lib/Windows_x86_64/rel";
    private const string FsrBase = "https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/raw/7539ae8b6568ad29ed78a753404351daf3b5cca7/Kits/FidelityFX/signedbin";

    private static readonly RuntimeComponentSpec[] Specs =
    [
        new(
            "agility",
            "Direct3D 12 Agility SDK 1.620.2",
            "Núcleo D3D12 moderno requerido por todos los ports Larp/VODKA.",
            @"D3D12\D3D12Core.dll",
            true,
            ["https://api.nuget.org/v3-flatcontainer/microsoft.direct3d.d3d12/1.620.2/microsoft.direct3d.d3d12.1.620.2.nupkg"],
            [
                ("build/native/bin/x64/D3D12Core.dll", @"D3D12\D3D12Core.dll"),
                ("build/native/bin/x64/d3d12SDKLayers.dll", @"D3D12\d3d12SDKLayers.dll"),
            ]),
        new(
            "sdl3",
            "SDL 3.4.20",
            "Ventana, audio y soporte de mandos/DualSense en VODKA.",
            "SDL3.dll",
            true,
            ["https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20-win32-x64.zip"],
            [("SDL3.dll", "SDL3.dll")]),
        new(
            "dlss",
            "NVIDIA DLSS 310.9.16",
            "Reescalado y DLAA para tarjetas GeForce RTX.",
            @"dlss\nvngx_dlss.dll",
            false,
            [$"{DlssBase}/nvngx_dlss.dll"],
            []),
        new(
            "dlss-rr",
            "NVIDIA DLSS Ray Reconstruction 310.9.16",
            "Denoising por IA para iluminación Ray Tracing.",
            @"dlss\nvngx_dlssd.dll",
            false,
            [$"{DlssBase}/nvngx_dlssd.dll"],
            []),
        new(
            "streamline",
            "NVIDIA Streamline 2.14.16",
            "Marco oficial para DLSS Frame Generation y Reflex.",
            @"streamline\sl.interposer.dll",
            false,
            ["https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip"],
            [
                ("bin/x64/sl.interposer.dll", @"streamline\sl.interposer.dll"),
                ("bin/x64/sl.common.dll", @"streamline\sl.common.dll"),
                ("bin/x64/sl.dlss.dll", @"streamline\sl.dlss.dll"),
                ("bin/x64/sl.dlss_g.dll", @"streamline\sl.dlss_g.dll"),
                ("bin/x64/sl.reflex.dll", @"streamline\sl.reflex.dll"),
                ("bin/x64/sl.pcl.dll", @"streamline\sl.pcl.dll"),
                ("bin/x64/nvngx_dlssg.dll", @"streamline\nvngx_dlssg.dll"),
            ]),
        new(
            "mfg",
            "Universal MFG-Unlocker 1.7.3",
            "Habilita Multi-Frame Generation en RTX 20/30/40 junto con Streamline.",
            @"mfg\MFGUnlocker.dll",
            false,
            ["https://github.com/dashdogy/MFG-Unlocker/releases/download/v1.7.3/MFGUnlocker-v1.7.3.zip"],
            [("MFGUnlocker.dll", @"mfg\MFGUnlocker.dll")]),
        new(
            "fsr",
            "AMD FidelityFX FSR DX12",
            "Reescalado y Frame Generation FSR 3.1/4 firmado.",
            @"fsr\amd_fidelityfx_loader_dx12.dll",
            false,
            [
                $"{FsrBase}/amd_fidelityfx_loader_dx12.dll",
                $"{FsrBase}/amd_fidelityfx_upscaler_dx12.dll",
                $"{FsrBase}/amd_fidelityfx_framegeneration_dx12.dll",
            ],
            []),
        new(
            "xess",
            "Intel XeSS 3.0.2",
            "Reescalado Intel XeSS compatible con cualquier GPU DX12.",
            @"xess\libxess.dll",
            false,
            ["https://github.com/intel/xess/releases/download/v3.0.2/XeSS_SDK_3.0.2.zip"],
            [
                ("bin/libxess.dll", @"xess\libxess.dll"),
                ("bin/libxess_fg.dll", @"xess\libxess_fg.dll"),
                ("bin/libxell.dll", @"xess\libxell.dll"),
            ]),
    ];

    public static string ResolveRuntimeBaseDir(RunnerProfile profile, AppConfig config)
    {
        string root = LarpInstaller.RunnerRootDir(profile, config);
        string exe = LarpInstaller.ExePath(profile, config);
        string? exeDir = Path.GetDirectoryName(exe);
        if (!string.IsNullOrEmpty(exeDir)
            && string.Equals(Path.GetFileName(exeDir), "bin", StringComparison.OrdinalIgnoreCase))
        {
            return exeDir;
        }
        return root;
    }

    public static IReadOnlyList<RuntimeComponentStatus> InspectComponents(RunnerProfile profile, AppConfig config)
    {
        string baseDir = ResolveRuntimeBaseDir(profile, config);
        bool usesBin = profile.ExeRelativePath.StartsWith("bin", StringComparison.OrdinalIgnoreCase);

        var result = new List<RuntimeComponentStatus>(Specs.Length);
        foreach (RuntimeComponentSpec spec in Specs)
        {
            string expected = Path.Combine(baseDir, spec.PrimaryRelPath);
            bool installed = File.Exists(expected);
            long size = installed ? SafeFolderOrFileSize(Path.GetDirectoryName(expected)!, expected, spec.PrimaryRelPath) : 0;
            bool required = spec.Id == "agility" || (!usesBin && spec.IsRequiredForRootLayout);
            result.Add(new RuntimeComponentStatus(
                spec.Id, spec.Title, spec.Description, spec.PrimaryRelPath,
                installed, required, size, expected));
        }

        return result;
    }

    public static async Task InstallComponentAsync(
        string componentId,
        RunnerProfile profile,
        AppConfig config,
        IProgress<string> log,
        IProgress<double> progress,
        CancellationToken ct)
    {
        RuntimeComponentSpec spec = Specs.FirstOrDefault(s => s.Id.Equals(componentId, StringComparison.OrdinalIgnoreCase))
            ?? throw new ArgumentException($"Componente desconocido: {componentId}", nameof(componentId));

        string baseDir = ResolveRuntimeBaseDir(profile, config);
        Directory.CreateDirectory(baseDir);
        string baseFull = Path.GetFullPath(baseDir);

        log.Report("[components] " + I18n.F("str.ports.install_library_fmt", spec.Title));

        if (spec.ZipMappings.Length > 0)
        {
            string url = spec.ArchivesOrUrls[0];
            string tempZip = Path.Combine(Path.GetTempPath(), $"scarlett-comp-{spec.Id}-{Guid.NewGuid():N}.zip");
            try
            {
                await DownloadFileAsync(url, tempZip, progress, ct);
                int written = ExtractMappedEntries(tempZip, baseFull, spec.ZipMappings, spec.VerifyPeHeader);
                if (written == 0)
                    throw new InvalidDataException($"No se encontraron los ficheros esperados dentro de {Path.GetFileName(url)}.");
                log.Report("[components] " + I18n.F("str.ports.install_library_ready_fmt", spec.Title));
            }
            finally
            {
                TryDeleteFile(tempZip);
            }
        }
        else
        {
            string folderRel = Path.GetDirectoryName(spec.PrimaryRelPath) ?? "";
            for (int i = 0; i < spec.ArchivesOrUrls.Length; i++)
            {
                string url = spec.ArchivesOrUrls[i];
                string fileName = Path.GetFileName(new Uri(url).AbsolutePath);
                string target = Path.GetFullPath(Path.Combine(baseFull, folderRel, fileName));
                EnsureWithinBase(baseFull, target);

                string tempFile = Path.Combine(Path.GetTempPath(), $"scarlett-dll-{Guid.NewGuid():N}.tmp");
                try
                {
                    int idx = i;
                    int total = spec.ArchivesOrUrls.Length;
                    var subProgress = new Progress<double>(p => progress.Report((idx + p) / total));
                    await DownloadFileAsync(url, tempFile, subProgress, ct);
                    if (spec.VerifyPeHeader && fileName.EndsWith(".dll", StringComparison.OrdinalIgnoreCase))
                        ValidatePeHeader(tempFile, fileName);

                    Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                    File.Move(tempFile, target, overwrite: true);
                }
                finally
                {
                    TryDeleteFile(tempFile);
                }
            }
            progress.Report(1.0);
            log.Report("[components] " + I18n.F("str.ports.install_library_ready_fmt", spec.Title));
        }
    }

    public static async Task<int> InstallAllMissingAsync(
        RunnerProfile profile,
        AppConfig config,
        IProgress<string> log,
        IProgress<double> progress,
        CancellationToken ct)
    {
        var missing = InspectComponents(profile, config).Where(c => !c.IsInstalled).ToList();
        if (missing.Count == 0)
        {
            log.Report("[components] " + I18n.T("str.ports.install_libraries_present"));
            return 0;
        }

        for (int i = 0; i < missing.Count; i++)
        {
            int idx = i;
            var itemProg = new Progress<double>(p => progress.Report((idx + p) / missing.Count));
            await InstallComponentAsync(missing[i].Id, profile, config, log, itemProg, ct);
        }

        return missing.Count;
    }

    private static int ExtractMappedEntries(
        string zipPath,
        string baseFull,
        (string ZipEntrySuffix, string TargetRelPath)[] mappings,
        bool verifyPe)
    {
        using ZipArchive archive = ZipFile.OpenRead(zipPath);
        int written = 0;

        foreach ((string suffix, string targetRel) in mappings)
        {
            string normSuffix = suffix.Replace('\\', '/');
            ZipArchiveEntry? entry = archive.Entries.FirstOrDefault(e =>
                !string.IsNullOrEmpty(e.Name)
                && e.FullName.Replace('\\', '/').EndsWith(normSuffix, StringComparison.OrdinalIgnoreCase));

            if (entry is null)
                continue;

            string target = Path.GetFullPath(Path.Combine(baseFull, targetRel));
            EnsureWithinBase(baseFull, target);

            string tempOut = target + ".tmp";
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            try
            {
                entry.ExtractToFile(tempOut, overwrite: true);
                if (verifyPe && targetRel.EndsWith(".dll", StringComparison.OrdinalIgnoreCase))
                    ValidatePeHeader(tempOut, targetRel);
                File.Move(tempOut, target, overwrite: true);
                written++;
            }
            catch
            {
                TryDeleteFile(tempOut);
                throw;
            }
        }

        return written;
    }

    private static async Task DownloadFileAsync(string url, string dest, IProgress<double>? progress, CancellationToken ct)
    {
        using HttpResponseMessage response = await Http.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, ct);
        response.EnsureSuccessStatusCode();
        long total = response.Content.Headers.ContentLength ?? 0;

        await using Stream input = await response.Content.ReadAsStreamAsync(ct);
        await using FileStream output = File.Create(dest);
        byte[] buffer = new byte[81920];
        long done = 0;
        int read;
        while ((read = await input.ReadAsync(buffer, ct)) > 0)
        {
            await output.WriteAsync(buffer.AsMemory(0, read), ct);
            done += read;
            if (total > 0)
                progress?.Report((double)done / total);
        }
    }

    private static void ValidatePeHeader(string filePath, string label)
    {
        Span<byte> header = stackalloc byte[2];
        using FileStream fs = File.OpenRead(filePath);
        if (fs.Read(header) != 2 || header[0] != (byte)'M' || header[1] != (byte)'Z')
            throw new InvalidDataException($"El archivo descargado ({label}) no tiene cabecera PE/DLL válida.");
    }

    private static void EnsureWithinBase(string baseFull, string target)
    {
        string prefix = baseFull.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar) + Path.DirectorySeparatorChar;
        if (!target.StartsWith(prefix, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"Ruta fuera del directorio del port: {target}");
    }

    private static long SafeFolderOrFileSize(string folder, string primaryFile, string relPath)
    {
        try
        {
            if (relPath.Contains(Path.DirectorySeparatorChar) && Directory.Exists(folder))
                return Directory.EnumerateFiles(folder, "*.dll", SearchOption.TopDirectoryOnly).Sum(f => new FileInfo(f).Length);
            return File.Exists(primaryFile) ? new FileInfo(primaryFile).Length : 0;
        }
        catch
        {
            return 0;
        }
    }

    private static void TryDeleteFile(string path)
    {
        try { if (File.Exists(path)) File.Delete(path); } catch { /* ignore */ }
    }
}
