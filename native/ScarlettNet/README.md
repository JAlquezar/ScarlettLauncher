# ScarlettNet.asi (Native RAGE 9 Runtime Bridge v2.12)

100% original clean-room C++17 Windows plugin (`Apache-2.0`) for **Scarlett Launcher** and **Scarlett Server Host**.

- **Zero third-party mod code:** Built strictly on Win32 APIs (`WinHTTP`, `Winsock2`, `PSAPI`) and clean x64 RAGE 9 ABI trampolines (`GameAbi.h`, `TickHook.h`, `RemotePeers.h`) with zero dependencies on VISE Luau or Menyoo source code.
- **Session Contract:** Resolves `scarlett_session.json` from the DLL folder, `%LARP_DATA_DIR%\..\mods`, or `<cwd>\mods` (compatible with both direct runner load and external shadow-copy runtimes).
- **Phase 2–4 Active Features (Build 1.0.2.1):**
  - Clean `script_tick` (`0x03DE2550`) trampoline hook with SEH isolation.
  - **Online Anti-Pause:** keeps gameplay running when `allowPause: false` in active server sessions (`SET_GAME_PAUSED(false)` + clears `USER_PAUSE`/`MENU_PAUSE`).
  - **20 Hz Telemetry:** reads `PLAYER_PED_ID`, `GET_ENTITY_COORDS`, `GET_ENTITY_HEADING`, and active vehicle model (`GET_ENTITY_MODEL`) and broadcasts `SYNC:` over non-blocking UDP.
  - **3D Remote Player Sync (Phase 2B):** `RemotePeerManager` (`RemotePeers.h`) streams & spawns remote player peds (`_CREATE_PED_OUTFIT` + `GET_CLOSEST_PED`), sets mission ownership/invincibility, animates walking smoothly via `TASK_GO_STRAIGHT_TO_COORD`, and safely deletes timed-out peers (`DELETE_PED`).
  - **World & Admin Sync:** applies server weather (`SET_WEATHER_TYPE`), clock (`SET_CLOCK_TIME` / `PAUSE_CLOCK`), and live Admin teleports (`SET_ENTITY_COORDS_NO_OFFSET`).
- **Phase 5 Active Features (v2.12.0):**
  - **SYNC v2** append-only wire extension: `tickMs`, linear velocity, yaw quaternion, seat, `vehNetId`, weapon hash and health (old clients keep working).
  - **Remote 3D vehicles:** async spawn per model (`CREATE_VEHICLE`), mission ownership, capped dead-reckoning (250 ms) with exponential smoothing, snap >20 m and anti-jitter rest rules.
  - **Passengers / drive-by:** wire `seat` (0 = driver, 1+ = passengers) mapped to `SET_PED_INTO_VEHICLE` (`-1`, `0..`) with defensive re-seating.
  - **Head-bone nametags:** `GET_PED_BONE_COORDS` (`0x796E` = `SKEL_Head`) validated against the ped position with `z + 1.05` fallback.
  - **Weapon sync:** `GET_SELECTED_PED_WEAPON` -> `SET_CURRENT_PED_WEAPON` best-effort replication.
  - **Teleport dedupe:** drops duplicate `teleport` commands repeated within 1.2 s across poll batches.

## Build (MSVC 2022 Build Tools x64)

```powershell
powershell -ExecutionPolicy Bypass -File native\ScarlettNet\build.ps1
```

Outputs `plugins\ScarlettNet.asi` (statically linked `/MT`, ready for standalone distribution).

## Entity registry and checks without the game

| File | What it does |
|---|---|
| `EntityWire.h` | Byte format of the registry messages, shared with the server through test vectors |
| `EntityRules.h` | Rules without game calls: ownership, epochs, pose playback, retries, revive window |
| `EntityBody.h`, `EntitySync.h` | Applies the rules to the game: creates, moves, seats and damages the copies |
| `SessionLogs.h` | Keeps the logs of the last sessions in `mods\logs` |

```powershell
powershell -ExecutionPolicy Bypass -File native\ScarlettNet\selfcheck.ps1   # rules and byte format, also in CI
powershell -ExecutionPolicy Bypass -File native\ScarlettNet\interop.ps1     # real client code against a real server, over an invented world
```

`interop.ps1` needs the `ScarlettServer` repository next to this one. It starts twelve servers at once; with `-AtOnce 4 -Retry`, as CI runs it, they go in fours, and what came late gets one more try, alone.
