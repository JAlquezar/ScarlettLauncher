using System.IO;
using System.Reflection.PortableExecutable;

namespace ScarlettLauncher.Services;

public enum GameBuildState
{
    Expected,
    Other,
    Incomplete,
    NotAProgram,
    Unreadable,
}

/// <summary>
/// Which build of the game the player has. The ports and ScarlettNet look for things at fixed places of one build, and with another
/// one the game closes without saying why. Only the headers are read: hashing 115 MB at each refresh of the window would be felt.
/// </summary>
public static class GameBuild
{
    public const string Supported = "1.0.2.1";

    private const int SupportedStamp = 0x6AF783D4;
    private const int SupportedImageSize = 0x0B06D000;

    public static GameBuildState Read(string exePath)
    {
        try
        {
            using var file = new FileStream(exePath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            var headers = new PEHeaders(file);
            if (headers.PEHeader is not { } program)
                return GameBuildState.NotAProgram;
            if (headers.CoffHeader.TimeDateStamp != SupportedStamp || program.SizeOfImage != SupportedImageSize)
                return GameBuildState.Other;

            long end = headers.SectionHeaders.Select(s => (long)s.PointerToRawData + s.SizeOfRawData).DefaultIfEmpty(0).Max();
            return file.Length < end ? GameBuildState.Incomplete : GameBuildState.Expected;
        }
        catch (BadImageFormatException)
        {
            return GameBuildState.NotAProgram;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return GameBuildState.Unreadable;
        }
    }

    /// <summary>What to tell the player, or null when it is the right one.</summary>
    public static string? Explain(GameBuildState state) => state switch
    {
        GameBuildState.Expected => null,
        GameBuildState.Other => I18n.F("str.preflight.build_other_fmt", Supported),
        GameBuildState.Incomplete => I18n.T("str.preflight.build_incomplete"),
        GameBuildState.NotAProgram => I18n.T("str.preflight.build_not_a_program"),
        _ => I18n.T("str.preflight.build_unreadable"),
    };
}
