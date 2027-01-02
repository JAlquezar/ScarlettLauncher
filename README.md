# Scarlett Launcher

Desktop launcher for Windows that installs, updates, and launches open-source compatibility runners (starting with **LarpCity** and extensible via a configurable multi-port catalog). Scarlett Launcher **never includes, downloads, or distributes any game files**: it only locates the user's own installation and manages external compatibility runtimes, mods, and co-op tools.

**Website:** https://scarlett.jalquezar.com · **Community and support:** [Discord](https://discord.gg/QuKAtzvj3Q)

[Ports that you already have](docs/INSTALLED_PORTS.md) ([en español](docs/PORTS_INSTALADOS.md)) · [Two games in one PC](docs/TWO_GAMES.md) ([en español](docs/DOS_JUEGOS.md)) · [Privacy](docs/PRIVACY.md) ([en español](docs/PRIVACIDAD.md)) · [Report a security problem](SECURITY.md) · [Contribute](CONTRIBUTING.md)

- **Platform:** Windows 10 / 11 x64
- **Stack:** .NET 8 (`net8.0-windows`), WPF, zero external NuGet packages
- **License:** **Apache-2.0** (see [`LICENSE`](LICENSE) and [`NOTICE.md`](NOTICE.md) for required attribution on forks and derivative works)
- **Version:** `2.4.1` (with `ScarlettNet.asi v2.26.0` + `scarlett_script.dll` + `scarlett_opus.dll`, RFC 8032 Ed25519 signed delta updates, `scarlett://` deep links, redacted crash bundle, Streamer Privacy, LAN UDP discovery & `ScarlettBackend v0.4.0` Hub integration)

---

## 1. Key Features

| Area | Capabilities |
|---|---|
| **Home** | Auto-detects the game folder (`game_scarlett_master.exe`), validates critical files before launch, checks runner updates, offers guided pipeline precompilation (`LARP_PRELOAD=1`), and launches Series X / Series S or stops sessions cleanly. |
| **Ports** | Live ranking from the **PortWatch VI** Lab (score, FPS on your card, VRAM), refreshed every minute while the page is open. Reviewed catalog (`catalog/ports.json`, read from this repository with a built-in copy) with downloads from GitHub, Forgejo, GitLab and Radicle, SHA-256 checks and resumed downloads. Settings per port, limited to what the installed program really takes, with a preview of the exact command. |
| **Mods & Modpacks** | Curated 1-click mod catalog (`VISE` & `Menyoo DX12`) with SHA-256 verification, release update checks, local `.zip`/`.dll`/`.asi`/`.luau` import, manifest-backed enable/disable stashing, named **Modpacks**, and Safe Mode (`LARP_NO_MODS=1`). |
| **Servers & Online** | Servers shown as cities at night, where every lit window is someone playing, with concurrent probing (`SemaphoreSlim`), Ping/Players/Favorites/Recent sorting, region/tag filtering, recent history & Home **Reconnect** card, banners/rules/Discord/Web links, user profiles (`PlayerId`, avatar color, bio), favorites with Windows DPAPI encrypted passwords (`CredentialVault`), 1-click SHA-256 verified server mod updates, and native Discord Rich Presence IPC. |
| **Native Plugin (`ScarlettNet.asi`) & Session Bridge** | Original clean-room C++17 runtime plugin (`native/ScarlettNet/`, zero third-party SDK dependencies) paired with `ScarlettNetBridge` (`mods/scarlett_session.json`), `LiveSessionMonitor`, and unified **"Connect & Play"** (modpack switch + SHA-256 mod check + auth + runner launch). |
| **Play / Console** | Live stdout/stderr output stream from the active runner, real-time pipeline compilation progress bar, and actionable crash/exit-code diagnostics (`crashes.log` offset lookup & common GPU/VRAM fixes). |
| **Visual Personalization & Testing** | Dynamic runtime accent color presets, configurable backdrop opacity slider, custom backdrop image loader (`ThemeService`), full xUnit `dotnet test` suite (`tests/ScarlettLauncher.Tests/`), CI/Release automation, and end-user guide ([`docs/USER_GUIDE.md`](docs/USER_GUIDE.md)). |
| **Settings, Hardware & Saves** | Direct DXGI GPU/VRAM presets and `IDXGIOutput6` HDR peak-nits inspection, target monitor window placement, dated `.zip` save/storage backups with safe pre-restore snapshots, comment-preserving editors for `settings.ini`, `menu_style.ini`, and `controls.ini`, `larp.exe zip-logs`, live FPS/draw telemetry, and EN/ES + community JSON i18n. |

### Localization (i18n) & Community Translations
- Built-in **English (`en.json`)** and **Spanish (`es.json`)** with instant live switching in **Settings → General & Display** (`Auto` follows Windows UI culture).
- Anyone (or an AI assistant) can add a new language without recompiling: copy `locales/en.json` to `<code>.json` (see [`locales/README.md`](locales/README.md)), drop it into `locales\` or `%LOCALAPPDATA%\ScarlettLauncher\locales\`, and click **Reload languages**. Missing keys fall back to English automatically.

### Safety & Reliability
- **Integrity-verified installs & updates:** Downloads official GitHub Releases, verifies SHA-256 (`digest`, `.sha256` sidecars, or `SHA256SUMS.txt`), and extracts with *zip-slip* protection while preserving `data/`, `mods/`, and `cache/`.
- **Launcher self-updater:** Automated GitHub Actions release builds (`v*` tags) publish a single-file `.zip` + `SHA256SUMS.txt`. The launcher verifies SHA-256, swaps files via `.update-old` backups with automatic rollback on error, and restarts cleanly using `--wait-pid`.
- **Single-instance guard:** Prevents accidental duplicate launcher instances via `Mutex`.

---

## 2. LarpCity Launch Contract

Official LarpCity packages launch via `series-x.cmd` / `series-s.cmd` -> `bin\launch.ps1`. Scarlett Launcher invokes `larp.exe` directly using `ProcessStartInfo.ArgumentList` (no fragile shell quoting):

```text
Larp\bin\larp.exe run "<game_dir>\game_scarlett_master.exe" --execute
                  [--console series-s] [--stream-budget <MB>] -- [-skipToIIS]
```

| Setting | Behavior |
|---|---|
| Working directory | `Larp\` (resolves `bin\shader-replace`, `bin\dlss`, `bin\fsr`) |
| `LARP_CACHE_DIR` / `LARP_DATA_DIR` | `Larp\cache` / `Larp\data` |
| `LARP_FRAME_RATE` | `30` / `40` / `60` |
| `LARP_DLSS_PATH` / `LARP_FSR_PATH` | `Larp\bin\dlss` / `Larp\bin\fsr` |
| `LARP_DS_TRIGGERS`, `LARP_PROMPTS`, `LARP_TRAINER` | `1`, `auto`, `1` |
| `LARP_HDR`, `LARP_MFG_UNLOCKER`, `LARP_PRELOAD` | Set only when enabled or precompiling |
| Inherited `LARP_*` variables | Cleared before launch to prevent stale overrides |

`options.ini` is rewritten preserving comments so manual `.cmd` launches remain consistent, and `game-dir.txt` is kept up to date.

---

## 3. Code Structure

| File / Folder | Responsibility |
|---|---|
| `MainWindow.xaml` / `.xaml.cs` | Shell, navigation, settings, and logging. |
| `MainWindow.Runner.cs` | Runner installation/repair, preflight checks, launch, preload tracking, and diagnostics. |
| `MainWindow.Ports.cs` | Multi-port catalog UI, custom port management, and PortWatch VI radar. |
| `MainWindow.Mods.cs` | Mod manager UI, update checks, local import, and Safe Mode toggle. |
| `MainWindow.Online.cs` | Co-Op P2P relay controls and extensible server directory UI. |
| `MainWindow.Session.cs` | Unified "Connect & Play" orchestration, live session banner, and `ScarlettNet.asi` deployment. |
| `Services/ScarlettNetBridge.cs` & `LiveSessionMonitor.cs` | Session JSON writer, native plugin deployment, and live announcements/kick/reconnect polling. |
| `native/ScarlettNet/` | 100% original clean-room C++17 source (`ScarlettNet.cpp`) + MSVC build script (`build.ps1`). |
| `MainWindow.Settings.cs` | `settings.ini` / `controls.ini` editors, monitor info, and log diagnostics. |
| `MainWindow.Update.cs` | Self-update UI and restart orchestration. |
| `Services/Ports/` & `catalog/ports.json` | The ports: where each one is published, how it is installed and started, its settings, and the PortWatch ranking. `catalog/runners.json` stays for versions before v2.15.0. |
| `Services/ModCatalog.cs` & `catalog/mods.json` | Curated mod profiles (`VISE`, `Menyoo DX12`) with rename/preserve rules. |
| `Services/ScarlettServerClient.cs` & `Services/OnlineService.cs` | FiveM-style HTTP client (`/api/info`, `/api/join`, `/api/directory`), `ScarlettServerProvider`, Menyoo relay helper, and `LocalRelayHost`. |
| `Services/SectionedIni.cs`, `DisplayDetector.cs`, `DiagnosticsTools.cs` | Section-aware INI editor, Win32 monitor enumeration, and `zip-logs` helper. |
| `Services/LocalizationService.cs` & `locales/*.json` | Embedded English, Spanish and Brazilian Portuguese packs, community drop-in discovery, and live WPF resource switching. |
| `Services/ModManager.cs` & `Services/ModManifest.cs` | SHA-256 mod installs, local imports, `.scarlett-mods` manifest, and enable/disable stash. |
| `Services/PortWatchClient.cs` | Read-only PortWatch VI `tracker.json` client with GitHub raw mirror fallback. |
| `Services/LauncherUpdater.cs` | SHA-256 self-updater, `.update-old` rollback, and `--wait-pid` handoff. |
| `Services/PreflightValidator.cs` | Pre-launch checks for game and runner assets. |
| `Services/PipelinePreloader.cs` | Cache inspection and live `LARP_PRELOAD` / pipeline progress parser. |
| `Services/ErrorDiagnostics.cs` | Actionable diagnostics for exit codes and `crashes.log` offsets. |
| `GitHubReleases.cs` / `LarpInstaller.cs` / `LarpRunner.cs` | GitHub API client, safe zip extraction, and process lifecycle. |
| `AppConfig.cs` / `OptionsIni.cs` / `DarkTitleBar.cs` | JSON config persistence, INI editor, and dark title bar P/Invoke. |
| `MainWindow.Theme.cs` & `Services/ThemeService.cs` | Live accent presets, backdrop opacity slider & custom backdrop image selector. |
| `tests/ScarlettLauncher.Tests/` | Automated xUnit tests (fake `larp.exe` contract, INI round-trip, anti zip-slip, DPAPI, i18n parity). |
| `docs/USER_GUIDE.md`, `docs/GUIA_DO_JOGADOR.md` & `docs/progress.html` | End-user guide, in English and in Brazilian Portuguese, and local progress dashboard for Chrome. |

---

## 4. Build & Run

```powershell
dotnet build ScarlettLauncher.csproj -c Release -o ..\build\ScarlettLauncher
..\build\ScarlettLauncher\ScarlettLauncher.exe
```

Requires the **.NET 8 SDK** (or the `Microsoft.WindowsDesktop.App 8.x` runtime on Windows x64). Self-contained single-file packages are built automatically by `.github/workflows/release.yml` on `v*` tags.

---

## 5. Roadmap

1. **Phase 1 (`v0.1.0` — Done):** P0 stabilization — runner update detection, `LARP_PRELOAD=1` progress tracking, crash diagnostics, preflight validation, single-instance guard, Apache-2.0 + `NOTICE.md`.
2. **Phase 2 (`v0.2.0` — Done):** GitHub Actions CI & automated Releases (`.zip` + `SHA256SUMS.txt`) + self-updater with SHA-256 verification, rollback, and `--wait-pid`.
3. **Phase 3 (`v0.3.0` — Done):** Configurable multi-port catalog (`catalog/runners.json`) + live **PortWatch VI** radar + English `README.md` + local progress dashboard.
4. **Phase 4 (`v0.4.0` — Done):** Mod Manager (`VISE`, `Menyoo DX12` catalog with SHA-256, update checks, local `.zip`/`.asi`/`.dll`/Luau import, manifest-backed enable/disable, and `LARP_NO_MODS=1` Safe Mode).
5. **Phase 5 (`v0.5.0` — Done):** Online / Co-Op tab (`Menyoo` P2P relay & extensible `IServerProvider` server directory), comment-preserving `settings.ini` / `controls.ini` editors, display/HDR overrides (`LARP_DISPLAY_MODE`, `LARP_RESOLUTION`, `LARP_HDR_MAX_NITS`), and `zip-logs` diagnostics.
6. **Phase 6 (`v0.6.0` — Done):** JSON-based i18n (`EN` / `ES` built in) with live switching, template export, and automatic discovery of community-contributed `locales/*.json` packs.
7. **Phase 7 (`v0.7.0` — Done):** AAA visual overhaul (original AI-generated backdrop, glassmorphic hero cards, slim scrollbars, pill sub-tabs, live status pills) and FiveM-style Server Browser connecting cleanly to standalone `ScarlettServer` hosts & Master Directories.
8. **Phase 8 (`v0.8.0` — Done):** Priority Server Browser + Player Profile & Favorites (DPAPI encrypted passwords), synced per-server player stats, server-required mods inspector & 1-click SHA-256 installer, visible AI backdrop + custom multi-size icons, and `ScarlettServer v0.2.0` (100% original native UDP relay, player DB, moderation/bans, and admin tools).
9. **Phase 9 (`v0.9.0` — Done):** Pro player experience — dated save/storage `.zip` backups with pre-restore safety snapshots, DXGI 1.6 GPU/VRAM presets & `IDXGIOutput6` HDR peak detection + target monitor window placement, `menu_style.ini` editor, switchable Modpacks, and live status-bar FPS/frame-time/draw telemetry + play-time counter.
10. **Phase 10 (`v0.10.0` — Done):** FiveM-level Server Browser & Social — concurrent server probing, Ping/Players/Favorites/Recent sorting, region/tag filters, recent servers + Home quick reconnect card, server banners/rules/links, pre-connect SHA-256 mod integrity checks with progress bar, and zero-NuGet Discord Rich Presence IPC.
11. **Phase 11 (`v0.11.0` — Done):** Native Clean-Room `ScarlettNet.asi` C++17 Plugin (`WinHTTP` + `Winsock2`, zero VISE/Menyoo dependency), unified **"Connect & Play"** workflow, `scarlett_session.json` session bridge, and live server announcements / kick / auto-reconnect notifications (`LiveSessionMonitor`).
12. **Phase 12 (`v1.0.0` — Done):** Final Polish, Visual Personalization (`ThemeService` accents/opacity/custom backdrop), automated `dotnet test` xUnit suite + GitHub Actions CI, self-contained single-file publish readiness, and [`docs/USER_GUIDE.md`](docs/USER_GUIDE.md).

---

## 6. Legal Notice

Independent open-source project, not affiliated with or endorsed by Rockstar Games, Take-Two Interactive, Microsoft, LarpCity, PortWatch VI, or any third-party mod authors. Intended **strictly for legally obtained copies** of the title. All source code and visual assets in this repository are original clean-room implementations (see [`NOTICE.md`](NOTICE.md)).
