# ScarlettNet.asi (Native RAGE 9 Runtime Bridge v2.1)

100% original clean-room C++17 Windows plugin (`Apache-2.0`) for **Scarlett Launcher** and **Scarlett Server Host**.

- **Zero third-party mod code:** Built strictly on Win32 APIs (`WinHTTP`, `Winsock2`, `PSAPI`) and clean x64 RAGE 9 ABI trampolines (`GameAbi.h`, `TickHook.h`, `RemotePeers.h`) with zero dependencies on VISE Luau or Menyoo source code.
- **Session Contract:** Resolves `scarlett_session.json` from the DLL folder, `%LARP_DATA_DIR%\..\mods`, or `<cwd>\mods` (compatible with both `larp.exe` direct load and `ViceHook.dll` shadow copies).
- **Phase 2A + 2B Active Features (Build 1.0.2.1):**
  - Clean `script_tick` (`0x03DE2550`) trampoline hook with SEH isolation.
  - **Online Anti-Pause:** keeps gameplay running when `allowPause: false` in active server sessions (`SET_GAME_PAUSED(false)` + clears `USER_PAUSE`/`MENU_PAUSE`).
  - **20 Hz Telemetry:** reads `PLAYER_PED_ID`, `GET_ENTITY_COORDS`, `GET_ENTITY_HEADING`, and active vehicle model (`GET_ENTITY_MODEL`) and broadcasts `SYNC:` over non-blocking UDP.
  - **3D Remote Player Sync (Phase 2B):** `RemotePeerManager` (`RemotePeers.h`) streams & spawns remote player peds (`_CREATE_PED_OUTFIT` + `GET_CLOSEST_PED`), sets mission ownership/invincibility, animates walking smoothly via `TASK_GO_STRAIGHT_TO_COORD`, and safely deletes timed-out peers (`DELETE_PED`).
  - **World & Admin Sync:** applies server weather (`SET_WEATHER_TYPE`), clock (`SET_CLOCK_TIME` / `PAUSE_CLOCK`), and live Admin teleports (`SET_ENTITY_COORDS_NO_OFFSET`).

## Build (MSVC 2022 Build Tools x64)

```powershell
powershell -ExecutionPolicy Bypass -File native\ScarlettNet\build.ps1
```

Outputs `plugins\ScarlettNet.asi` (statically linked `/MT`, ready for standalone distribution).
