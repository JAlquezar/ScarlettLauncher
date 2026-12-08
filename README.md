# Scarlett Launcher

Launcher de escritorio para **LarpCity** (`larp`), la capa de compatibilidad que ejecuta el título de
Xbox Series en Windows con los archivos que aporta el usuario. El launcher **no incluye, descarga ni
distribuye el juego**: solo instala el runner de código abierto, lo actualiza y lo arranca con la
configuración elegida.

- Plataforma: Windows 10/11 x64
- Stack: .NET 8 (`net8.0-windows`), WPF, sin dependencias NuGet
- Licencia: **Apache-2.0** (con archivo [`NOTICE.md`](NOTICE.md) obligatorio para derivados/forks)
- Versión: 0.2.0

---

## 1. Qué hace

| Página | Función |
|---|---|
| **Inicio** | Detecta la carpeta del juego (`game_scarlett_master.exe`), muestra el estado del runner y lanza Series X / Series S o detiene la sesión. |
| **Jugar** | Consola de registro en vivo con el stdout/stderr de `larp.exe` (el mismo texto que queda en `Larp\logs\play.log`), botones de arranque y parada, y limpieza del log. |
| **Ajustes** | Carpetas de juego y de runner, canal (NVIDIA/AMD), consola, límite de FPS, presupuesto de streaming, HDR10, MFG Unlocker, salto de intro y argumentos extra. |

Además:

- **Instalar / actualizar el runner** desde GitHub Releases (`larpcity/larp`): elige `FULL` en una
  instalación nueva y `UPDATE` cuando ya hay una, comprueba actualizaciones frente a `BUILD.txt`,
  verifica el **SHA-256** publicado en el campo `digest` de la release y extrae el zip con
  protección contra *zip-slip*. Nunca sobrescribe `Larp\data`, `Larp\mods` ni `Larp\cache`
  (partidas, mods y caché de shaders del jugador).
- **Validaciones previas al arranque** y botón de reparación (`FULL`) si faltan archivos clave del runner.
- **Precompilado guiado de pipelines** (`LARP_PRELOAD=1`) con progreso en vivo desde la salida de `larp.exe`.
- **Diagnóstico de errores**: traduce códigos de salida y líneas conocidas de `play.log`/`crashes.log` a
  pasos concretos en español, distinguiendo parada manual del usuario frente a crash.
- **Auto-actualización del launcher**: comprueba releases en GitHub (`JAlquezar/ScarlettLauncher`),
  verifica tamaño y **SHA-256** (`digest` o `SHA256SUMS.txt`), aplica el reemplazo con respaldo
  `.update-old` y *rollback* ante error, y reinicia con `--wait-pid`.
- **Instancia única** mediante `Mutex` para evitar ejecuciones simultáneas por accidente.
- **Escribe `game-dir.txt`** (lo que hace `configure.cmd`) y **`options.ini`** respetando sus
  comentarios.
- **Persiste la configuración** en `%LOCALAPPDATA%\ScarlettLauncher\config.json`.

## 2. Cómo arranca el juego (el contrato que replica)

El paquete oficial arranca con `series-x.cmd` / `series-s.cmd` → `bin\launch.ps1`. Scarlett Launcher
hace exactamente lo mismo, sin PowerShell de por medio:

```
Larp\bin\larp.exe run "<carpeta del juego>\game_scarlett_master.exe" --execute
                  [--console series-s] [--stream-budget <MB>] -- [-skipToIIS]
```

| Elemento | Valor |
|---|---|
| Directorio de trabajo | `Larp\` (para que `bin\shader-replace`, `bin\dlss`, `bin\fsr` resuelvan) |
| `LARP_CACHE_DIR` | `Larp\cache` |
| `LARP_DATA_DIR` | `Larp\data` |
| `LARP_FRAME_RATE` | 30 / 40 / 60 |
| `LARP_DLSS_PATH` / `LARP_FSR_PATH` | `Larp\bin\dlss` / `Larp\bin\fsr` |
| `LARP_DS_TRIGGERS`, `LARP_PROMPTS`, `LARP_TRAINER` | `1`, `auto`, `1` |
| `LARP_HDR`, `LARP_MFG_UNLOCKER` | solo si se marcan en Ajustes |
| Variables `LARP_*` heredadas | se borran antes de arrancar (como hace `launch.ps1`) |

`options.ini` solo lo lee `launch.ps1`, no `larp.exe`; por eso el launcher lo traduce a variables y
argumentos, y además lo reescribe para que el paquete siga siendo coherente si se abre a mano.

## 3. Estructura del código

| Archivo | Responsabilidad |
|---|---|
| `MainWindow.xaml` / `.xaml.cs` | UI y orquestación (navegación, estado, instalación, arranque). |
| `AppConfig.cs` | Modelo de configuración y persistencia JSON. |
| `GitHubReleases.cs` | Cliente de la API de GitHub, elección de asset y descarga con progreso. |
| `LarpInstaller.cs` | Verificación SHA-256, extracción segura y conservación de datos del jugador. |
| `LarpRunner.cs` | `ProcessStartInfo` con lista de argumentos (sin comillas frágiles), entorno, lectura asíncrona y `Kill(entireProcessTree)`. |
| `OptionsIni.cs` | Lector/escritor de `options.ini` y detección de la carpeta del juego. |
| `DarkTitleBar.cs` | Barra de título oscura (`DwmSetWindowAttribute`). |

## 4. Compilar y ejecutar

```powershell
cd ScarlettLauncher
dotnet build -c Release -o ..\_build\ScarlettLauncher
..\_build\ScarlettLauncher\ScarlettLauncher.exe
```

Requisitos: .NET 8 SDK (o el runtime `Microsoft.WindowsDesktop.App 8.x` para el binario publicado).

## 5. Diferencias con Americas Launcher

| | Americas Launcher 2.5.1 | Scarlett Launcher 0.1.0 |
|---|---|---|
| Tamaño | ~28.400 líneas C#, 63 archivos, 2 paquetes NuGet | ~900 líneas C#, 7 archivos, 0 paquetes |
| Runners | 8 (Darner, FoxHound, ReVIctory, CNF ×3, Leila, SandBar) + 3 personalizados | LarpCity (canal NVIDIA/AMD) |
| Instalación | zip/GitHub por runner, `configure.cmd`, build con cargo | zip de release + SHA-256 + `game-dir.txt` |
| Ajustes | editor completo de `settings.ini`/`menu_style.ini`/`controls.ini` con anotaciones | `options.ini`, consola, FPS, budget, HDR, MFG, args |
| Extras | auto-update propio, Discord RPC, Portwatch, 13 idiomas, HDR/monitor por DXGI | — |
| Enfoque | producto generalista | mínimo viable, fácil de auditar |

## 6. Hoja de ruta

1. **Tanda 1 (completada)**: detección de updates del runner, precompilado guiado (`LARP_PRELOAD=1`), diagnóstico de crashes, validaciones pre-arranque, instancia única, licencia Apache-2.0 + `NOTICE.md`.
2. **Tanda 2 (completada)**: workflows de GitHub Actions (`ci.yml` y `release.yml` con `.zip` + `SHA256SUMS.txt`) y auto-actualización del launcher con SHA-256, rollback y `--wait-pid`.
3. **Tanda 3**: catálogo multi-port configurable (`runners.json`) + radar de estado en vivo con PortWatch VI.
4. **Tanda 4**: gestor de mods (catálogo `VISE` / `Menyoo DX12`, importación local, activar/desactivar con manifiesto).
5. **Tanda 5**: pestaña Online / Co-Op (relay y salas para Menyoo + adaptador para servidores dedicados futuros) y editores de `settings.ini` / `menu_style.ini` / HDR por DXGI.

## 7. Aviso

Proyecto independiente, sin relación con Rockstar Games, Take-Two, Microsoft ni con los autores de
LarpCity, VIctory, CNF o Americas Launcher. Pensado **solo para copias del juego obtenidas
legalmente**. El runner y este launcher no contienen código ni archivos del juego.
