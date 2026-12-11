Scarlett Launcher
Copyright 2026 JAlquezar

This product includes software developed by JAlquezar for the Scarlett Launcher project
(https://github.com/JAlquezar/ScarlettLauncher), licensed under the Apache License, Version 2.0.

================================================================================
Clean-Room Design & Functional Reference Traceability
================================================================================

All source code, XAML views, visual assets (app.ico / app.png), and UI strings
in Scarlett Launcher are original clean-room implementations. No code, XAML,
assets, or translations have been copied from third-party launchers or mods.

External repositories and feeds studied strictly at a functional / behavioral
level (what features and file contracts exist, not how they are implemented):

| Fecha | Repositorio / Fuente | Funciones observadas | Declaración |
|---|---|---|---|
| 2026-12-08 | `isaac-btw/AmericasLauncher` | Flujo de instalación FULL/UPDATE desde releases, arranque de runners, conservación de `data/` y `mods/`, detección de actualizaciones, auto-update | Implementación 100% propia (clean-room) |
| 2026-12-08 | `figa-0/vicemods6-app` | Concepto de hub/gestor de mods desacoplado del contrato de arranque del runner | Implementación 100% propia (clean-room) |
| 2026-12-08 | `joeplenty/menyoo-dx12` | Contrato de instalación en `mods\` (`MenyooDX12.dll` + `menyooStuff\`) y arquitectura de relay/co-op P2P | Implementación 100% propia (clean-room) |
| 2026-12-08 | `letilav0/VISE` | Contrato de script extender (`.asi` / Luau) en carpeta de mods del runner | Implementación 100% propia (clean-room) |
| 2026-12-08 | `4lwayz/portwatch-vi` | Esquema público `tracker.json` para estado de ports de la comunidad | Implementación 100% propia (clean-room) |
| 2026-12-09 | `larp` (`larp-hle`), `letilav0/VISE` (`profiles/1.0.2.1.json`, `docs/natives-verified-1.0.2.1.md`), `joeplenty/menyoo-dx12` (`docs/MULTIPLAYER.md`) | Interoperabilidad ABI RAGE 9 (tabla RVAs factuales build `1.0.2.1`, struct `RageNativeCallCtx`, arquitectura Co-Op 20 Hz) | Implementación C++17 100% original en `native/ScarlettNet/` (0 código de terceros) |
| 2026-12-09 | `letilav0/VISE` (`docs/re-deep/ped-spawning-population-1.0.2.1.md`, `ped-flags-anims-tasks-1.0.2.1.md`) | Interoperabilidad ABI RAGE 9 build `1.0.2.1` verificada con `dumpbin /disasm`: spawn asíncrono `_CREATE_PED_OUTFIT` (radianes y padding `+0x30`), `DELETE_PED` 16B zeroing y struct `GoStraightParams` | Implementación C++17 100% original en `native/ScarlettNet/RemotePeers.h` (0 código de terceros) |
| 2026-12-09 | Análisis binario directo `game_scarlett_master.exe` Build `1.0.2.1` (`dumpbin /disasm`) | Verificación directa del contrato GC RAGE 9: `lock_heap`/`unlock_heap` (`0x00671590`/`0x00671B00`), `scrProgram->ranges` (`+0x144`/`+0x148`), descriptor `scrType` (`0x88` bytes) e invariante de tamaño en `0x0558F170` | Implementación C++17 100% original en `native/ScarlettNet/` (0 código de terceros) |
| 2026-12-10 | Análisis binario directo `game_scarlett_master.exe` Build `1.0.2.1` (`dumpbin /disasm`) | Verificación directa de `GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD` (`0x03C0C570`), `ENTITY::GET_ENTITY_HEALTH` (`0x03C09F50`), `PED::GET_PED_MAX_HEALTH` (`0x04BCD2C0`), `PED::IS_PED_DEAD_OR_DYING` (`0x04BD0030`) y layout de resultado completado en `Task<Ped>` (`+0x12` estado `5`, `+0x28` `NativeHandle` 16B) | Implementación C++17 100% original en `native/ScarlettNet/` (0 código de terceros) |
| 2026-12-10 | Análisis binario directo `game_scarlett_master.exe` Build `1.0.2.1` (`dumpbin /disasm`) y `letilav0/VISE` (`docs/re-deep/`) | Verificación directa de `PED::SET_PED_MONEY` (`0x04BDA140`), `PLAYER::GET/SET/CLEAR_PLAYER_WANTED_LEVEL` (`0x03E885A0`/`0x03E91DB0`/`0x03E83400`), `MAP::BLIP_ADD_FOR_ENTITY` (`0x044BC040`), `MAP::REMOVE_BLIP` (`0x044C2080`), `VEHICLE::CREATE_VEHICLE` (`0x04A80260`), `OBJECT::CREATE_OBJECT` (`0x04C129C0`), `WEAPON::GIVE_WEAPON_TO_PED` (`0x04A87F20`), `WEAPON::IS_WEAPON_VALID` (`0x04A8BA90`), `STREAMING::IS_MODEL_IN_CDIMAGE` (`0x044699E0`) y hash `MurmurHash3_x64_128` para modelos | Implementación C++17 100% original en `native/ScarlettNet/` (0 código de terceros) |
| 2026-12-10 | Análisis binario directo `game_scarlett_master.exe` Build `1.0.2.1` (`dumpbin /disasm`) | Verificación directa de `ENTITY::SET_ENTITY_HEALTH` (`0x03C13BE0`), `PED::_SET_PED_ARMOUR_ATTRIBUTE` (`0x04BD79E0`), `VEHICLE::SET_VEHICLE_FIXED` (`0x04A93300`), `PED::SET_PED_INTO_VEHICLE` (`0x04BF8EA0`), `MAP::BLIP_ADD_FOR_COORDS` (`0x044BBFE0`) y `MAP::SET_BLIP_COORDS` (`0x044C28C0`) | Implementación C++17 100% original en `native/ScarlettNet/` (0 código de terceros) |
| 2026-12-10 | Análisis binario directo `game_scarlett_master.exe` Build `1.0.2.1` (`dumpbin /disasm`) | Verificación directa de `PLAYER::SET_POLICE_IGNORE_PLAYER` (`0x03E90FF0`), `PLAYER::SET_MAX_WANTED_LEVEL` (`0x03E90B70`) y `VEHICLE::DELETE_VEHICLE` (`0x04A80530`) | Implementación C++17 100% original en `native/ScarlettNet/` (0 código de terceros) |
| 2026-12-10 | Análisis binario directo `game_scarlett_master.exe` Build `1.0.2.1` (`dumpbin /disasm`) | Verificación directa de `PLAYER::SET_PLAYER_CONTROL` (`0x04507D60`) y `PLAYER::SET_PLAYER_MODEL` (`0x044FCDC0`) + lector propio XInput/winmm DualSense | Implementación C++17 100% original en `native/ScarlettNet/` (0 código de terceros) |
| 2026-12-10 | `letilav0/VISE` (MIT: `profiles/natives.1.0.2.1.json`, `docs/re-deep/player-swap-and-mods-1.0.2.1.md`, `wardrobe_catalog_data.hpp`) & `larp` (`larp-hle` `menu_share`) | RVAs factuales Build `1.0.2.1` (`_CHANGE_PLAYER_TO_PED`, `_CHANGE_PLAYER_PERSCHAR_ASYNC`, Outfit Collection API, props/dirt/wetness, hashes de prendas MIT y protocolo de página `0x5A524F580000`) | Implementación C++17 100% original en `native/ScarlettNet/` (`InputBlocker.h`, `GameAbi.h`, `NametagOverlay.h`, `ScarlettNet.cpp`) |
| 2026-12-11 | `RParagon/Launcher-do-rafa` (MIT, capturas públicas de `README.md`) | Inspiración de layout visual: cabecera superior compacta, lista rápida de ports en sidebar, hero banner del port activo y tarjetas verticales con carátula | Implementación WPF/C# 100% original en `MainWindow.Shell.cs`, `MainWindow.PortGallery.cs` y `Services/PortCoverService.cs`; arte IA original (0 código o assets copiados) |
| 2026-12-11 | `letilav0/VISE` (MIT) & `ACDevkit/Kerosene` (MIT) | RVAs factuales Build `1.0.2.1` de look-inventory en vivo (`0x01AD8D40`, `0x01AD8A60`, `0x02772770`, `0x027993D0`, callbacks delegate) y nativas park/unpark (`0x03C134D0`, `0x03C14F80`, `0x044BD5C0`) | Implementación C++17 SEH 100% original en `native/ScarlettNet/GameAbi.h` y `ScarlettNet.cpp` (0 código copiado) |
| 2026-12-11 | `vyksav/4PlayersCoop` (GPL-3.0, revisión solo lectura de `README.md` y estructura) | Análisis funcional de co-op local: nametags anclados a hueso de cabeza (`GET_PED_BONE_COORDS`), sincronización de armas/armamento, pasajeros/drive-by en vehículos, toggle de fuego amigo y mecánica de abatido/revivir | Revisión puramente conceptual para Fases 5–6; 0 código, assets o binarios reutilizados |
| 2026-12-11 | `ReVIvedMP/ReVIved-MP` (GPL-3.0-or-later, revisión solo lectura de `README.md`, `docs/` y árbol de archivos) | Análisis funcional de co-op sobre RAGE: interpolación con retardo de render y extrapolación acotada a 250 ms, controlador de posición/yaw para vehículos remotos, reglas anti-jitter en reposo, asientos conductor/pasajero y adopción de vehículos del mundo existentes antes de spawnear | Revisión puramente conceptual para la Fase 5; 0 código, assets, textos o binarios reutilizados |
| 2026-12-11 | `DerpyLeader/SixM` (MIT, revisión solo lectura de `README.md`, `docs/`, `crates/sixm-protocol` y `crates/sixm-client/src/smooth.rs`) | Análisis funcional de arquitectura multijugador: ids de entidad con espacio propio, ownership con epoch/fencing, snapshots delta por cliente, culling por distancia, asientos validados en servidor y reloj de ticks para interpolación | Revisión puramente conceptual para Fases 5–6; 0 código reutilizado |
| 2026-12-11 | `letilav0/VISE` (MIT, `bin/profiles/natives.1.0.2.1.json` del runner instalado) | RVAs y hashes factuales Build `1.0.2.1` de `ENTITY::GET_ENTITY_VELOCITY`, `PED::GET_SEAT_PED_IS_USING`, `PED::GET_PED_BONE_COORDS`, `WEAPON::GET_SELECTED_PED_WEAPON`, `WEAPON::SET_CURRENT_PED_WEAPON` y `PED::SET_PED_INTO_VEHICLE` | Implementación C++17 100% original en `native/ScarlettNet/GameAbi.h` (0 código copiado) |
| 2026-12-11 | `letilav0/VISE` (MIT, `docs/natives-verified-1.0.2.1.md`) | RVAs y celdas ABI factuales Build `1.0.2.1` de `ENTITY::GET_ENTITY_ROTATION` (`0x03C0A7B0`, 3 celdas), `ENTITY::SET_ENTITY_ROTATION` (`0x03C14D00`, 6 celdas), `ENTITY::SET_ENTITY_VELOCITY` (`0x03C14F10`, 4 celdas), `ENTITY::SET_ENTITY_CAN_BE_DAMAGED` (`0x03C13310`, 3 celdas), `PED::IS_PED_SHOOTING` (`0x04BD1930`, 2 celdas), `PED::APPLY_DAMAGE_TO_PED` (`0x04BD88B0`, 8 celdas), `PED::_GET_PED_ARMOUR_ATTRIBUTE` (`0x04BCB960`, 3 celdas), `WEAPON::HAS_PED_GOT_WEAPON` (`0x04A881D0`, 5 celdas) y `WEAPON::_GET_PED_CURRENT_HELD_WEAPON` (`0x04A85C40`, 2 celdas) | Implementación C++17 100% original en `native/ScarlettNet/` (0 código copiado) |
| 2026-12-11 | `skuza-oss/vodka` (GPL-3.0, revisión funcional de `README.md` y `scripts/get-runtimes.ps1`) | Contrato de lanzamiento CLI de runner externo (`vodka.exe run ...`), variables `LARP_*` (`LARP_CACHE_DIR`, `LARP_DLSS_PATH`, `LARP_STREAMLINE_DIR`, `LARP_MFG_UNLOCKER`) y descarga oficial verificada de runtimes en `Vodka\` | Runner externo bajo GPL-3.0 NO redistribuido; integración clean-room 100% propia en catálogo, instalador y `LarpRunner` (0 código o assets copiados) |

================================================================================
External Runtimes & Game Files Notice
================================================================================

- Upstream compatibility runners (such as LarpCity `larp`, licensed under
  GPL-3.0-or-later, and VODKA `skuza-oss/vodka`, licensed under GPL-3.0) are
  NOT bundled or redistributed in Scarlett Launcher. The launcher downloads
  official releases directly from their upstream repositories at user request
  and executes them as separate external processes.
- Scarlett Launcher does not include, download, or distribute any game files.
