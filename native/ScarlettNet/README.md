# ScarlettNet.asi (Native Runtime Bridge)

100% original clean-room C++17 Windows plugin (`Apache-2.0`) for **Scarlett Launcher** and **Scarlett Server Host**.

- **Zero third-party mod code:** Built strictly on standard Win32 APIs (`WinHTTP` + `Winsock2`) with zero dependencies on VISE Luau or Menyoo.
- **Session Contract:** Reads `scarlett_session.json` (written automatically by Scarlett Launcher inside the active runner's `mods\` folder on connect), polls `<serverUrl>/api/commands/poll?token=<sessionToken>` every 2.5 s, logs & appends JSONL events (`scarlett_events.jsonl`), and emits `HELLO:<sessionToken>` UDP keepalive packets to `<relayAddress>` every 15 s.

## Build (MSVC 2022 Build Tools x64)

```powershell
powershell -ExecutionPolicy Bypass -File native\ScarlettNet\build.ps1
```

Outputs `plugins\ScarlettNet.asi` (statically linked `/MT`, ready for standalone distribution).
