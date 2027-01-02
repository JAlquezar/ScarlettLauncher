# Scarlett Launcher v1.20.1 — End-User Guide

Em português: [GUIA_DO_JOGADOR.md](GUIA_DO_JOGADOR.md).

Welcome to **Scarlett Launcher**, an open-source (`Apache-2.0`) Windows launcher for compatibility ports/runners, mods, hardware presets, save backups, and dedicated community servers.

> **Legal Notice:** Scarlett Launcher never ships or downloads game files. You must provide your own legally obtained installation containing `game_scarlett_master.exe` and `.rpf` archives.

---

## 1. Requirements
- **OS:** Windows 10 / 11 (64-bit)
- **Runtime:** Installed inside the self-contained single-file release (or .NET 8 Desktop Runtime for framework-dependent builds)
- **Optional:** Visual Studio C++ Build Tools (only if rebuilding `ScarlettNet.asi` from `native/ScarlettNet/`)

## 2. First-Time Setup
1. Open **ScarlettLauncher.exe** and check **Home** — the launcher auto-detects `game_scarlett_master.exe` or lets you browse for the folder manually.
2. Go to **Ports**. The list is the live **PortWatch VI** ranking, with the ones that suit your card first. Choose one to see how it runs for other players and what it needs.
   - A port that is already on your PC is used where it is, without installing anything: see [INSTALLED_PORTS.md](INSTALLED_PORTS.md).
3. Click **Install**. Downloads are verified via SHA-256 when the author publishes it and extracted safely while preserving `data/`, `mods/`, and `cache/`.
4. On your first launch, run **Prepare game (precompile pipelines)** on **Home** if the shader/pipeline cache is empty.

## 3. Hardware, HDR & Save Backups
- Open **Settings -> Hardware, Saves & Menu** to auto-detect your GPU/VRAM via DXGI 1.6, apply recommended `series-s` / `series-x` + `stream_budget` presets, import HDR peak nits from `IDXGIOutput6`, choose your target display monitor, and create dated `.zip` backups of `saves/` and `storage/`.
- Open **Settings -> General & Display** to customize UI **Language** (English, Spanish, Brazilian Portuguese or drop-in `locales/<code>.json`), **Accent Color**, **Backdrop Opacity**, and **Custom Backdrop Image**.

## 4. Mods & Modpacks
- In **Mods**, install curated packages with SHA-256 verification, import local `.zip`/`.asi`/`.dll`/script files, toggle individual mods cleanly without deleting files, or save named **Modpacks** linked to specific servers.
- Enable **Safe Mode (`LARP_NO_MODS=1`)** to test vanilla stability without uninstalling mods.

## 5. Online / Community Servers (`ScarlettServer`)
- Write the code that a friend gives you, such as `K2YB-RHVP-ECR9`, to enter their server without its address and without anybody opening ports. The launcher has to stay open while you play.
- In **Online / Co-Op > Servers**, the list is on the left, and the server that you choose is shown big beside it, with its photograph behind the whole page. One click chooses a server and a double click enters it. A black and white photograph is a server that does not answer. The host can use a picture in its place: from 900 x 420 pixels it fills the page, and a smaller one is shown only in the list.
- **Enter with a code** also takes an address (`IP:port`), keeps a server in your list and looks for servers in your network. Passwords that you ask it to remember are encrypted with your Windows user.
- **More about this server** shows what you have in it, the mods that it asks for, its rules and its links.
- Your name, your character, your keys and your voice are in **Your profile and keys**, on the same page.
- The launcher remembers the key of each server. If one day the server at the same address has another, it asks you before sending anything: whoever runs it may have installed it again, or it may be another server.
- When a server says that it is going to restart, the game stays open and you go back in by yourself as soon as it is on again. The launcher has to be open. It is turned off in **Settings > Hardware, Saves & Menu**.
- Click **Play** to automatically switch to any linked Modpack, verify/download mandatory mods (SHA-256), write `mods/scarlett_session.json`, deploy the native clean-room **`ScarlettNet.asi`** bridge, and launch the game with live announcement & reconnect monitoring.

- To try a server as two players with only one PC, see [TWO_GAMES.md](TWO_GAMES.md).

### The menu inside the game (F1)
Press **F1** in the game, also when you play alone. It needs Microsoft WebView2, like the pages of the servers.

| Tab | What it has |
|---|---|
| **Servers** | The same list as the launcher, with people and ping, your favorites and the last ones you played, a box to search or to write an address or a code, and **Quick play**, which looks for a server with people and a good ping and tries up to three. |
| **Settings** | Voice (microphone with a level bar, noise, volume, how far you hear), your steering wheel if there is one, privacy, language and the key of this menu. What you change works at once. |
| **Keys** | Every key of Scarlett and of the resources of the server you are in, with the whisper, speak and shout key. Enter changes one, Del removes it and Backspace brings back the usual one. |
| **Console** | What the plugin writes in its log, and a line to run any order, such as `/bug the car disappeared`. |

- **The launcher has to be open to enter a server**: only it has your identity. If it is closed, the menu says so, and the list appears by itself when you open it. Settings, keys and console work without it, and the launcher takes what you changed when it opens.
- When a server has files that are not on your PC yet, the game tells you how many they are and how big before it downloads them. You can say yes once, always for that server, or no. **Settings > Ask before downloading** turns the question off.
- The key is changed in the menu itself or in **Settings** of the launcher. `/menu` in the chat opens it, `/menu off` leaves it without a key and `/menu on` gives it back.
- If the menu does not answer, **Shift+Esc** closes it.

### Gamepads
The gamepads of Xbox, PlayStation (DualShock 4 and DualSense) and Switch Pro work in the menus of Scarlett and in the pages of the servers, by USB or Bluetooth and without another program. The menus write the buttons as they are on yours.

- **Speak**: hold **RB** or **R1** and press down on the cross. It is changed in **F1 > Keys**, next to the key to speak, or in the launcher.
- While a menu is open, the character does not hear the gamepad.
- `/pad` says which one is being read. `/pad off` leaves the PlayStation and Switch ones only for the game, and `/pad on` brings them back.
- The game itself hears them through the port. If yours does not move the character, look at the gamepad settings of the port.
- A Switch gamepad by USB only speaks when the port wakes it up. If our menus do not hear it, use Bluetooth.

### Steering wheels
Plug it in, also in the middle of a game, and get into a car in a server. It steers, and its pedals, its clutch, its handbrake and its buttons work. The wheels are read with DirectInput, which comes with Windows: no other program is needed, only the driver of its maker.

- **The first time**, open **F1 > Settings > Steering wheel > Adjust it**. It asks you to turn it to the left and to press each pedal, one after the other. The G29, the G920 and the G923 of Logitech already know their pedals and can drive without it.
- In the same place there are bars that move with the wheel and the pedals, how far you have to turn it, the dead zone, which button does what, and the **force**.
- **The force** pulls to the middle, more the faster you go, gets lighter when the front wheels slide or are in the air, and lets you feel a crash. It begins low: raise it little by little, because some wheels can hurt a hand. At zero the motor does not move.
- The first time, leave the car still with your hands off the wheel for a few seconds. It moves a little by itself to see which way its motor pushes. Until it knows, there is no force.
- It only drives cars, motorbikes and boats. On foot, in a plane, in a menu, in the chat or with another window in front it does nothing, and its motor stops.
- **Degrees of your wheel** has to be the same number as in the program of its maker.
- `/wheel` says which one is being read, `/wheel force 30` changes its force, `/wheel off` leaves it alone and `/wheel on` brings it back.
- A wheel that Windows shows as an Xbox gamepad is left to the game, so that it does not count twice. Many have a switch or a button to choose the PC mode, which is the one with force.

## 6. Hosting Your Own 2nd-PC Server
Use **Scarlett Server Host** (`ScarlettServer v0.5.0+`) — it requires **no GTA 6 installation or heavy GPU**, supports `--headless --profile <name>`, native UDP real-time world sync, modular resources, roles/whitelist/backups, and Discord Webhooks.
