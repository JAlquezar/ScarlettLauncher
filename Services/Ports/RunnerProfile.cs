using System.Text.Json.Serialization;

namespace ScarlettLauncher.Services;

/// <summary>A port: where it is published, how its package is laid out and how it is started.</summary>
public sealed class RunnerProfile
{
    public string Id { get; set; } = "";
    public string Name { get; set; } = "";
    public string Description { get; set; } = "";
    public string GpuTag { get; set; } = "NVIDIA / AMD";
    public string RepoOwner { get; set; } = "";
    public string RepoName { get; set; } = "";

    /// <summary>The repository when it is not on GitHub, in any form <see cref="RepoSource"/> reads.</summary>
    public string Source { get; set; } = "";

    /// <summary>Other places where the same developer publishes the same port, asked when the first does not answer.</summary>
    public List<string> Mirrors { get; set; } = new();

    /// <summary>Its name in PortWatch, where its marks and frame rates come from.</summary>
    public string PortWatchId { get; set; } = "";
    public string TagFilter { get; set; } = "";
    public bool IncludePrereleases { get; set; }

    /// <summary>A regular expression for the file to download. Wins over the two patterns below.</summary>
    public string AssetRegex { get; set; } = "";
    public string FullAssetPattern { get; set; } = "";
    public string UpdateAssetPattern { get; set; } = "";
    public string Subfolder { get; set; } = "";
    public string ExeRelativePath { get; set; } = "";

    /// <summary>The port's own launcher, inside its folder.</summary>
    public string LauncherRelativePath { get; set; } = "";

    /// <summary><c>larp</c>: Scarlett starts the engine. <c>launcher</c>: its own program does. <c>generic</c>: by template.</summary>
    public string LaunchKind { get; set; } = "generic";

    /// <summary>What the engine puts before the name of each of its variables: <c>LARP</c>, <c>CLANCY</c>…</summary>
    public string EnvPrefix { get; set; } = "";

    /// <summary>The command that prepares the shaders before playing. <c>none</c>: the engine does it by itself.</summary>
    public string PrepareCommand { get; set; } = "";

    /// <summary>The command that widens the shader heap of the NVIDIA driver: <c>nv-profile</c> or <c>nvprofile</c>.</summary>
    public string NvProfileCommand { get; set; } = "";
    public string ExtraArgsTemplate { get; set; } = "";

    /// <summary>The word before the path of the game when Scarlett starts the engine.</summary>
    public string RunCommand { get; set; } = "run";

    /// <summary>Variables without which it does not load mods, one in each line.</summary>
    public string ModsVariables { get; set; } = "";

    /// <summary>Its folder in <c>%LOCALAPPDATA%</c>, when nobody tells it another.</summary>
    public string LocalFolder { get; set; } = "";

    /// <summary>It loads mods from that folder, and does not look beside itself.</summary>
    public bool ModsOnlyInLocal { get; set; }
    public List<string> PreserveDirs { get; set; } = new() { "data", "data-online", "mods", "cache" };

    /// <summary>Components of <see cref="RuntimeComponentsService"/> its package leaves out and it needs.</summary>
    public List<string> Runtimes { get; set; } = new();
    public bool SupportsHeadlessPrecompile { get; set; }

    /// <summary>The package has a <c>shader-replace</c> folder and does not run well without it.</summary>
    public bool NeedsShaderReplace { get; set; }

    /// <summary>No longer offered. It stays for who has it installed.</summary>
    public bool Retired { get; set; }

    /// <summary>Scarlett does not install it, and uses the one that the player has. It is also retired, which is how it is not offered.</summary>
    public bool FoundOnly { get; set; }

    /// <summary>Its repository is gone: there is nothing to ask for.</summary>
    public bool OriginGone { get; set; }

    /// <summary>It cannot be installed from here, and this key of the language files says why.</summary>
    public string ManualReason { get; set; } = "";

    /// <summary>The ScarlettNet plugin has been played with on this port.</summary>
    public bool OnlineVerified { get; set; }
    public bool IsCustom { get; set; }

    [JsonIgnore]
    public bool IsLarpCompatible => string.Equals(LaunchKind, "larp", StringComparison.OrdinalIgnoreCase);

    /// <summary>There is a way to prepare the shaders from here without opening the game to play.</summary>
    [JsonIgnore]
    public bool CanPrepare => IsLarpCompatible && !PrepareCommand.Equals("none", StringComparison.OrdinalIgnoreCase);

    [JsonIgnore]
    public bool UsesOwnLauncher => string.Equals(LaunchKind, "launcher", StringComparison.OrdinalIgnoreCase);

    [JsonIgnore]
    public string VariablePrefix => string.IsNullOrWhiteSpace(EnvPrefix) ? "LARP" : EnvPrefix.Trim().ToUpperInvariant();

    [JsonIgnore]
    public RepoSource? Repo => RepoSource.Parse(!string.IsNullOrWhiteSpace(Source) ? Source
        : string.IsNullOrWhiteSpace(RepoOwner) || string.IsNullOrWhiteSpace(RepoName) ? "" : $"{RepoOwner}/{RepoName}");

    /// <summary>There is a place to ask for its versions and files that Scarlett can install.</summary>
    [JsonIgnore]
    public bool HasReleases => !OriginGone && ManualReason.Length == 0 && Repo is not null;

    [JsonIgnore]
    public string RepoSlug => Repo?.Slug ?? "";

    [JsonIgnore]
    public string RepoUrl => Repo?.WebUrl ?? "";
}
