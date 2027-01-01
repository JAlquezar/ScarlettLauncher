namespace ScarlettLauncher.Services;

/// <summary>
/// The ports Scarlett knows how to install and start. Each one points at the repository of its own developer,
/// and its layout, commands and variables were read from its package and its documentation (2026-12-31).
/// </summary>
public static class PortDefinitions
{
    private static readonly string[] Everyone = ["data", "data-online", "mods", "cache", "logs"];
    private static readonly string[] WithRuntimes =
        [.. Everyone, "D3D12", "dlss", "fsr", "streamline", "mfg", "xess", "dlss-int8", "ultrawide"];

    public static IReadOnlyList<RunnerProfile> Current() =>
    [
        new()
        {
            Id = "vodka-continued", PortWatchId = "vodka-continued", Name = "VODKA Continued", GpuTag = "NVIDIA / AMD",
            Description = "Continuación de VODKA por la comunidad. Carpetas y órdenes iguales a las de VODKA.",
            Source = "git.gtahub.st/ClemEsBot1/vodka-continued", AssetRegex = @"^vodka-continued-win64\.zip$",
            Subfolder = "VodkaContinued", ExeRelativePath = "vodka-continued.exe", LauncherRelativePath = "vodka-continued-launcher.exe",
            LaunchKind = "larp", NvProfileCommand = "nvprofile", EnvPrefix = "LARP", PrepareCommand = "prepare-shaders", SupportsHeadlessPrecompile = true,
            NeedsShaderReplace = true, PreserveDirs = [.. WithRuntimes],
        },
        new()
        {
            Id = "suspect", PortWatchId = "suspect", Name = "Suspect", GpuTag = "NVIDIA / AMD / Intel",
            Description = "Motor Classic de Suspect, con todas las librerías incluidas.",
            Source = "DKSus17/Suspect", AssetRegex = @"^Suspect-Classic-[\d.]+\.zip$",
            Subfolder = "Suspect", ExeRelativePath = "suspect-classic.exe", LaunchKind = "larp", EnvPrefix = "SUSPECT", NvProfileCommand = "nv-profile",
            PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "darner", PortWatchId = "darner", Name = "Darner", GpuTag = "NVIDIA / AMD / Intel",
            Description = "Motor nativo en un solo ejecutable. Casi todo se ajusta con F1 dentro del juego.",
            Source = "git.gtahub.st/TrustNo1/Darner", Mirrors = ["rad:z3ULDktgDAGeQZNxJa1e6gfoNzFzt@oak.radicle.garden"],
            AssetRegex = @"^darner\.exe$", Subfolder = "Darner", ExeRelativePath = "darner.exe",
            LaunchKind = "larp", EnvPrefix = "DARNER", NvProfileCommand = "nv-profile", PrepareCommand = "none", Runtimes = ["dlss", "dlss-rr", "fsr"], PreserveDirs = [.. WithRuntimes, "native"],
        },
        new()
        {
            Id = "mandy", PortWatchId = "mandy", Name = "Mandy", GpuTag = "NVIDIA / AMD / Intel",
            Description = "Motor Leonida. La primera vez prepara los shaders antes de abrir el juego.",
            Source = "MandyFR/mandy", Mirrors = ["git.getmandy.ch/Mandy/Mandy"], AssetRegex = @"^mandy-win64\.zip$",
            Subfolder = "Mandy", ExeRelativePath = "leonida.exe", LauncherRelativePath = "mandy-launcher.exe",
            LaunchKind = "larp", EnvPrefix = "LEONIDA", NvProfileCommand = "nv-profile", PrepareCommand = "first-start",
            Runtimes = ["agility", "sdl3", "dlss", "dlss-rr", "streamline", "fsr", "xess"], PreserveDirs = [.. WithRuntimes],
        },
        new()
        {
            Id = "clancy", PortWatchId = "clancy-larp", Name = "Clancy", GpuTag = "NVIDIA / AMD / Intel",
            Description = "Derivado de larp muy documentado, con copia de partidas y tienda sin conexión.",
            Source = "ka1qux/clancy-larp", AssetRegex = @"^Clancy-[\d.]+\.zip$",
            Subfolder = "Clancy", ExeRelativePath = @"bin\clancy.exe", LauncherRelativePath = "Clancy Launcher.exe",
            LaunchKind = "larp", EnvPrefix = "CLANCY", NvProfileCommand = "nv-profile", Runtimes = ["agility", "dlss", "dlss-rr", "fsr"],
            PreserveDirs = [.. Everyone, @"bin\D3D12", @"bin\dlss", @"bin\fsr"],
        },
        new()
        {
            Id = "larp-more-better", PortWatchId = "larp-more-better", Name = "Larp More Better", GpuTag = "NVIDIA / AMD",
            Description = "Prepara los archivos del juego una vez y se maneja desde su propio launcher.",
            Source = "larp-more-better/larp-more-better", Mirrors = ["git.gtahub.st/larp-more-better/larp-more-better"],
            AssetRegex = @"^LarpMoreBetter-[\d.]+\.zip$", Subfolder = "LarpMoreBetter",
            LauncherRelativePath = "larp-launcher.exe", LaunchKind = "launcher", PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "victory-bogdy", PortWatchId = "victory-bogdy", Name = "VIctory Bogdy", GpuTag = "NVIDIA / AMD",
            Description = "Su launcher descarga el motor que toca a tu tarjeta y lo mantiene al día.",
            Source = "https://victorybogdy.xyz/git/victory-bogdy/victory-bogdy", Mirrors = ["rad:zAcnoYcDAjaT2pVwiEwrtdHZ2DRk@iris.radicle.network"], TagFilter = "launcher-",
            AssetRegex = @"^VIctory-Bogdy-Launcher\.exe$", Subfolder = "VictoryBogdy",
            LauncherRelativePath = "VIctory-Bogdy-Launcher.exe", LaunchKind = "launcher", PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "coroq", PortWatchId = "coroq", Name = "Coroq", GpuTag = "NVIDIA / AMD / Intel",
            Description = "Biblioteca, ajustes, partidas y mods en su propio launcher. Emula mesh shaders en tarjetas antiguas.",
            Source = "git.gtahub.st/InternalEXE/coroq", Mirrors = ["rad:z4UZCHMaBaq3yLXwHoG1q5DXVQL5U@seed.radicle.garden"],
            AssetRegex = @"^Coroq-windows-x64\.zip$", Subfolder = "Coroq",
            LauncherRelativePath = "Coroq.exe", LaunchKind = "launcher", PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "tequila", PortWatchId = "recompdev-tequila", Name = "Tequila", GpuTag = "NVIDIA",
            Description = "Pensado para RTX. Instala sus librerías y se ajusta desde su propio launcher.",
            Source = "recompdev/tequila", AssetRegex = @"^tequila-win64\.zip$", Subfolder = "Tequila",
            LauncherRelativePath = "tequila-launcher.exe", LaunchKind = "launcher", PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "yotikz", PortWatchId = "yotikz", Name = "Yotikz", GpuTag = "NVIDIA / AMD",
            Description = "Paquete muy pequeño con launcher propio y mods de arrastrar y soltar.",
            Source = "Kosko4578/yotikz", AssetRegex = @"windows-x64\.zip$", Subfolder = "Yotikz",
            LauncherRelativePath = "Yotikz.exe", LaunchKind = "launcher", PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "palmline", PortWatchId = "palmline", Name = "Palmline", GpuTag = "NVIDIA / AMD",
            Description = "Trae mods propios: salpicadero al conducir, luces y coches voladores.",
            Source = "DismalWraps/Palmline", AssetRegex = @"^Palmline-[\d.]+\.zip$", Subfolder = "Palmline",
            ExeRelativePath = "palmline.exe", LauncherRelativePath = @"Palmline-Launcher\Palmline-Launcher.exe",
            LaunchKind = "larp", EnvPrefix = "PALMLINE", NvProfileCommand = "nv-profile", PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "vcrr", PortWatchId = "vcrr", Name = "VCRR", GpuTag = "NVIDIA",
            Description = "Para NVIDIA, con XeSS y generación de frames incluidos.",
            Source = "sh4rron/vcrr", AssetRegex = @"windows-nvidia-FULL\.zip$", Subfolder = "Vcrr",
            ExeRelativePath = @"bin\vcrr.exe", LauncherRelativePath = "vcrr-launcher.exe",
            LaunchKind = "larp", EnvPrefix = "VCRR", NvProfileCommand = "nv-profile", PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "darlinglucia", PortWatchId = "darlinglucia", Name = "DarlingLucia", GpuTag = "NVIDIA / AMD",
            Description = "Derivado de larp en paquete portable.",
            Source = "Praisser/DarlingLucia", AssetRegex = @"Portable\.zip$", Subfolder = "DarlingLucia",
            ExeRelativePath = @"bin\DarlingLucia.exe", LauncherRelativePath = "DarlingLucia Launcher.exe",
            LaunchKind = "larp", NvProfileCommand = "nv-profile", EnvPrefix = "LARP", Runtimes = ["agility", "dlss", "dlss-rr", "fsr"],
            PreserveDirs = [.. Everyone, @"bin\D3D12", @"bin\dlss", @"bin\fsr"],
        },
        new()
        {
            Id = "revive", PortWatchId = "victoryx", Name = "ReVIve", GpuTag = "AMD",
            Description = "Para Radeon. Solo publica versiones de desarrollo.",
            Source = "VictoryX-dev/Revive", IncludePrereleases = true, AssetRegex = @"^ReVIve-AMD-.*\.zip$", Subfolder = "ReVIve",
            ExeRelativePath = "revive-runtime.exe", LauncherRelativePath = "revive.exe",
            LaunchKind = "larp", EnvPrefix = "REVIVE", NvProfileCommand = "nv-profile", PrepareCommand = "prepare-pipelines", PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "merlin", PortWatchId = "tequila", Name = "Merlin", GpuTag = "NVIDIA / AMD / Intel",
            Description = "Para tarjetas dedicadas y portátiles, incluidas las integradas de AMD.",
            Source = "neon-agi/merlin", IncludePrereleases = true, AssetRegex = @"portable-windows-x64\.zip$", Subfolder = "Merlin",
            ExeRelativePath = @"runner\bin\merlin.exe", LauncherRelativePath = "launch.exe",
            LaunchKind = "larp", EnvPrefix = "MERLIN", NvProfileCommand = "nv-profile", PrepareCommand = "none", PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "wingvin", PortWatchId = "wingvin", Name = "WingVIn", GpuTag = "AMD",
            Description = "PengVIn para Windows. Solo tarjetas AMD.",
            Source = "rad:z3LpR11DDTA6XyYrPfBAXGt4DGCho@oak.radicle.garden", ManualReason = "str.ports.manual_wingvin",
            Subfolder = "WingVIn", LauncherRelativePath = "WingVIn.exe", LaunchKind = "launcher", PreserveDirs = [.. Everyone],
        },
        new()
        {
            Id = "pengvin", PortWatchId = "pengvin", Name = "PengVIn", GpuTag = "NVIDIA / AMD",
            Description = "El mejor valorado en PortWatch, pero solo existe para Linux.",
            Source = "rad:z2K8fticzSEZb5PF9YDFk2GHY3V3b@iris.radicle.network", ManualReason = "str.ports.manual_linux",
            Subfolder = "PengVIn", LaunchKind = "launcher",
        },
    ];

    /// <summary>Out of the list: their repository is gone or nobody keeps them. Who has one installed keeps using it.</summary>
    public static IReadOnlyList<RunnerProfile> Retired() =>
    [
        new()
        {
            Id = "larpcity-nvidia", Name = "LarpCity (NVIDIA)", GpuTag = "NVIDIA", RepoOwner = "larpcity", RepoName = "larp",
            Description = "Retirado de GitHub.", FullAssetPattern = "FULL", UpdateAssetPattern = "UPDATE",
            Subfolder = "Larp", ExeRelativePath = @"bin\larp.exe", LaunchKind = "larp", NvProfileCommand = "nv-profile", NeedsShaderReplace = true,
            PreserveDirs = [.. Everyone], Retired = true, OriginGone = true,
        },
        new()
        {
            Id = "larpcity-amd", Name = "LarpCity (AMD Radeon)", GpuTag = "AMD", RepoOwner = "larpcity", RepoName = "larp",
            Description = "Retirado de GitHub.", TagFilter = "-amd", IncludePrereleases = true, FullAssetPattern = "FULL", UpdateAssetPattern = "UPDATE",
            Subfolder = "Larp-AMD", ExeRelativePath = @"bin\larp.exe", LaunchKind = "larp", NeedsShaderReplace = true,
            PreserveDirs = [.. Everyone], Retired = true, OriginGone = true,
        },
        new()
        {
            Id = "vodka-nvidia", PortWatchId = "vodka", Name = "VODKA (NVIDIA RTX)", GpuTag = "NVIDIA", RepoOwner = "skuza-oss", RepoName = "vodka",
            Description = "Retirado de GitHub. VODKA Continued es su continuación.", FullAssetPattern = "win64",
            Subfolder = "Vodka", ExeRelativePath = "vodka.exe", LauncherRelativePath = "vodka-launcher.exe", LaunchKind = "larp", NvProfileCommand = "nvprofile",
            PrepareCommand = "prepare-shaders", SupportsHeadlessPrecompile = true, NeedsShaderReplace = true,
            PreserveDirs = [.. WithRuntimes], Retired = true, OriginGone = true, OnlineVerified = true,
        },
        new()
        {
            Id = "sixmoon-nvidia", PortWatchId = "sixmoon", Name = "SixMoon (NVIDIA)", GpuTag = "NVIDIA", RepoOwner = "srmooon", RepoName = "sixmoon",
            Description = "Sin mantenimiento.", FullAssetPattern = "windows", Subfolder = "SixMoon", LaunchKind = "larp", NvProfileCommand = "nv-profile", NeedsShaderReplace = true,
            PreserveDirs = [.. WithRuntimes], Retired = true,
        },
        new()
        {
            Id = "larp-iceboerg", Name = "Larp-AMD (iceboerg)", GpuTag = "AMD", RepoOwner = "iceboerg00", RepoName = "larp-amd",
            Description = "Retirado de GitHub.", FullAssetPattern = "larp-amd", Subfolder = "Larp-Iceboerg", LaunchKind = "larp", NeedsShaderReplace = true,
            PreserveDirs = [.. Everyone], Retired = true, OriginGone = true,
        },
        new()
        {
            Id = "scarlett-layer", Name = "Scarlett Layer", GpuTag = "NVIDIA / AMD", RepoOwner = "jadeowaowa", RepoName = "scarlett-layer",
            Description = "Sin mantenimiento.", IncludePrereleases = true, FullAssetPattern = "win64", Subfolder = "ScarlettLayer",
            ExtraArgsTemplate = "\"{game_exe}\"", Retired = true,
        },
        new()
        {
            Id = "xvalkyrie", Name = "XValkyrie", GpuTag = "NVIDIA / AMD", RepoOwner = "sammwyy", RepoName = "xvalkyrie",
            Description = "Sin mantenimiento.", IncludePrereleases = true, FullAssetPattern = "Win-x86_64", Subfolder = "XValkyrie",
            ExtraArgsTemplate = "\"{game_exe}\"", Retired = true,
        },
    ];

    /// <summary>
    /// Families that Scarlett does not install, and uses when it finds them (see <see cref="PortFinder"/>). Which one loads mods from where
    /// was read from the table of runners of FasterMP (NOTICE.md); none of them has been played with Scarlett.
    /// </summary>
    public static IReadOnlyList<RunnerProfile> FoundOnly() =>
    [
        new()
        {
            Id = "minixs", Name = "MiniXS", Description = "Derivado de larp.", Subfolder = "MiniXS", ExeRelativePath = "MiniXS.exe",
            LaunchKind = "larp", EnvPrefix = "LARP", RunCommand = "play", PrepareCommand = "none", PreserveDirs = [.. Everyone], Retired = true, FoundOnly = true,
        },
        new()
        {
            Id = "jaxe", Name = "Jaxe", Description = "Se abre con su propio programa.", Subfolder = "Jaxe", LauncherRelativePath = "jaxe.exe",
            LaunchKind = "launcher", EnvPrefix = "JAXE", LocalFolder = "jaxe", PreserveDirs = [.. Everyone], Retired = true, FoundOnly = true,
        },
        new()
        {
            Id = "revictory", Name = "ReVIctory", Description = "Solo carga mods si se le pide al abrirlo, y Scarlett se lo pide.", Subfolder = "ReVIctory",
            ExeRelativePath = "victory.exe", LaunchKind = "larp", EnvPrefix = "VICTORY", ModsVariables = "VICTORY_MODS=1", LocalFolder = "revictory", ModsOnlyInLocal = true,
            PrepareCommand = "none", PreserveDirs = [.. Everyone], Retired = true, FoundOnly = true,
        },
        new()
        {
            Id = "victory", Name = "Victory (OceanDrive, FoxHound, kilo-nvidia)", Description = "Carga los mods de su carpeta en AppData, no de la del programa.", Subfolder = "Victory",
            ExeRelativePath = "victory.exe", LaunchKind = "larp", EnvPrefix = "VICTORY", LocalFolder = "victory", ModsOnlyInLocal = true,
            PrepareCommand = "none", PreserveDirs = [.. Everyone], Retired = true, FoundOnly = true,
        },
    ];
}
