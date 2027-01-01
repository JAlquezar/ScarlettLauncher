using System.IO;
using System.Text;

namespace ScarlettLauncher.Services;

public enum DiagnosticSeverity
{
    Info,
    Success,
    Warning,
    Error
}

public sealed record DiagnosticResult(
    DiagnosticSeverity Severity,
    string Title,
    string Explanation,
    string ActionSteps);

/// <summary>
/// Translates LarpCity exit codes, live log lines, and <c>crashes.log</c> offsets into actionable
/// Spanish guidance for the player.
/// </summary>
public static class ErrorDiagnostics
{
    /// <param name="fall">What the plugin wrote about this time, if it did: it knows more than the exit code.</param>
    public static DiagnosticResult Diagnose(RunnerExitInfo exit, IReadOnlyList<string> recentLogLines, string larpDir, PluginFall? fall = null, string? dataDir = null)
    {
        if (exit.StoppedByUser)
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Info,
                "Sesión detenida por el usuario",
                "El runner se cerró manualmente desde el launcher.",
                "No se detectó ningún fallo. Puedes volver a iniciar cuando quieras.");
        }

        if (exit.ExitCode == 0)
        {
            return exit.WasPreload
                ? new DiagnosticResult(
                    DiagnosticSeverity.Success,
                    "Precompilado de pipelines completado",
                    "Los pipelines en caché se han compilado y guardado correctamente.",
                    "Ya puedes pulsar Jugar (Series X o Series S).")
                : new DiagnosticResult(
                    DiagnosticSeverity.Success,
                    "Sesión finalizada correctamente",
                    "El runner terminó con código 0.",
                    string.Empty);
        }

        string joinedLogs = string.Join("\n", recentLogLines);
        int? code = exit.ExitCode;

        if (code is -2005270523 or -2005270522)
        {
            string hex = code == -2005270523 ? "0x887A0005" : "0x887A0006";
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                $"GPU desconectada o colgada ({hex})",
                "Windows reinició el controlador gráfico (DXGI_ERROR_DEVICE_REMOVED / DEVICE_HUNG).",
                "• NVIDIA: abre PowerShell como Administrador y ejecuta: larp.exe nv-profile --mb 2048 (o 1024 en GPUs de 8 GB), y activa Resizable BAR + HAGS.\n" +
                "• AMD / VRAM justa: inicia en modo Xbox Series S y reduce el Presupuesto de streaming (ej. 2500 MB) en Ajustes.");
        }

        if (fall is not null && !exit.WasPreload && code != -2147483645)
            return PluginFallLog.Explain(fall);

        if (code == -1073741819)
        {
            if (exit.WasPreload)
            {
                return new DiagnosticResult(
                    DiagnosticSeverity.Error,
                    "Precompilado detenido por error de memoria (0xC0000005)",
                    "Los shaders/pipelines ya compilados se conservan en disco y puedes reanudar donde se quedó.",
                    "• Pulsa Precompilar de nuevo para continuar sin perder progreso.\n" +
                    "• Si repite, abre Ajustes -> PC y Componentes para comprobar Pagefile administrado por Windows y perfil NVIDIA, o baja CPU de Máximo a Alto/Medio.");
            }

            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                "Error de acceso a memoria (0xC0000005)",
                "Se produjo una violación de acceso durante la ejecución o compilación de shaders.",
                "• Si usas AMD Radeon (amdxc64.dll), cambia el Canal del runner a AMD en Ajustes y actualiza el runner.\n" +
                "• Prueba también a lanzar en Xbox Series S y revisa Larp\\logs\\play.log.");
        }

        if (code == -1073740791 || joinedLogs.Contains("WaterTarget", StringComparison.OrdinalIgnoreCase))
        {
            if (exit.WasPreload)
            {
                return new DiagnosticResult(
                    DiagnosticSeverity.Error,
                    "Falta memoria virtual o pila en precompilado (0xC0000409)",
                    "El compilador agotó el commit de memoria virtual o una aserción interna durante el precompilado (lo compilado se conserva).",
                    "• Revisa Ajustes -> PC y Componentes para activar Pagefile administrado por Windows.\n" +
                    "• Baja el perfil CPU de precompilado a Alto (75%) o Medio (50%) y pulsa Precompilar para continuar.");
            }

            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                "Error de asignación de textura (WaterTarget · 0xC0000409)",
                "El runner no pudo reservar la copia en host para WaterTarget o se quedó sin memoria virtual/VRAM.",
                "• Portátiles o CPUs con iGPU: fuerza Larp\\bin\\larp.exe a GPU de Alto Rendimiento en Configuración > Sistema > Pantalla > Gráficos.\n" +
                "• GPUs de 8 GB: usa Xbox Series S y fija Presupuesto de streaming = 2000 en Ajustes.\n" +
                "• Comprueba que la memoria virtual (archivo de paginación) de Windows esté administrada por el sistema en un SSD.");
        }

        if (code == 78 || joinedLogs.Contains("unsupported GPU", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                "GPU sin soporte DirectX Ray Tracing (código 78)",
                "El título y LarpCity requieren una GPU compatible con DXR y Shader Model 6.6.",
                "Se requiere una gráfica NVIDIA RTX serie 2000 o superior, o AMD RX serie 6000 o superior.");
        }

        if (code == -2147483645)
            return DiagnoseBreakpoint(dataDir ?? Path.Combine(larpDir, "data"), fall);

        if (joinedLogs.Contains("no replacement shaders", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                "Faltan los shaders de reemplazo",
                "No se encontró la carpeta bin\\shader-replace dentro de Larp.",
                "Pulsa \"Reparar runner (FULL)\" para reinstalar los archivos del runner sin borrar tus partidas ni mods.");
        }

        string codeDisplay = code is int c
            ? $"{c} (0x{unchecked((uint)c):X8})"
            : "desconocido";

        return new DiagnosticResult(
            DiagnosticSeverity.Error,
            $"El runner finalizó inesperadamente (código {codeDisplay})",
            "La sesión terminó con un código de salida distinto de cero.",
            "Revisa la pestaña Jugar o abre Larp\\logs\\play.log para ver las últimas líneas del error.");
    }

    private static DiagnosticResult DiagnoseBreakpoint(string dataDir, PluginFall? fall)
    {
        string tail = ReadCrashLogTail(Path.Combine(dataDir, "7952987A", "crashes.log"));

        if (tail.Contains("+0x3e42541", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                "Falta ttdb_graphics.ttpf (+0x3e42541)",
                "El juego golpeó el breakpoint esperado cuando falta data\\ttdb\\graphics\\ttdb_graphics.ttpf.",
                "Verifica que tu carpeta del juego contiene data\\ttdb\\graphics\\ttdb_graphics.ttpf completo.");
        }

        if (tail.Contains("+0x247af2d", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                "Resolución incompatible al iniciar (+0x247af2d)",
                "Una resolución personalizada en Larp\\data\\7952987A\\settings.ini provocó un assert de arranque.",
                "Actualiza el runner o elimina la línea resolution = ... de settings.ini para volver al valor por defecto.");
        }

        if (tail.Contains("+0x2219650", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                "DLAA nativo no soportado en Series S (+0x2219650)",
                "El modo Series S no soporta upscaler_mode = native a 1080p.",
                "Cambia upscaler_mode a quality o performance en settings.ini, o inicia en modo Xbox Series X.");
        }

        if (tail.Contains("+0x2237178", StringComparison.OrdinalIgnoreCase)
            || tail.Contains("+0x2237320", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                "Fallo al montar archivos .rpf (+0x2237178)",
                "Falta appdata0.rpf, está renombrado o game_scarlett_master.exe no está en la misma carpeta que los .rpf.",
                "Comprueba que game_scarlett_master.exe y appdata0.rpf estén juntos en la carpeta del juego.");
        }

        if (tail.Contains("+0x1ce6e13", StringComparison.OrdinalIgnoreCase)
            || tail.Contains("+0x29defb1", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                "Archivo .rpf dañado o truncado",
                "El juego falló al leer un paquete .rpf incompleto o corrupto.",
                "Verifica la integridad de tus archivos .rpf (especialmente levels.rpf y story000_restofworld.rpf).");
        }

        // The same place closes the game after thirty seconds of loading and after a lock that never opens.
        if (fall is not null)
            return PluginFallLog.Explain(fall);

        if (tail.Contains("+0x2215c35", StringComparison.OrdinalIgnoreCase)
            || tail.Contains("+0x23cf683", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Warning,
                "Watchdog de 30s activado durante carga pesada",
                "El bucle principal se detuvo más de 30 segundos (normalmente compilación inicial o lectura de disco).",
                "Vuelve a iniciar: los pipelines ya compilados en Larp\\cache se conservan y el siguiente arranque continuará donde se quedó.");
        }

        return new DiagnosticResult(
            DiagnosticSeverity.Error,
            "Breakpoint del motor (0x80000003 / -2147483645)",
            "El título alcanzó una aserción interna.",
            "Abre Larp\\data\\7952987A\\crashes.log y busca el desplazamiento +0x... en la última entrada #0.");
    }

    private static string ReadCrashLogTail(string path)
    {
        if (!File.Exists(path))
            return string.Empty;

        try
        {
            const int maxBytes = 4096;
            using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite);
            long start = Math.Max(0, stream.Length - maxBytes);
            stream.Seek(start, SeekOrigin.Begin);
            using var reader = new StreamReader(stream, Encoding.UTF8, detectEncodingFromByteOrderMarks: true);
            return reader.ReadToEnd();
        }
        catch
        {
            return string.Empty;
        }
    }
}
