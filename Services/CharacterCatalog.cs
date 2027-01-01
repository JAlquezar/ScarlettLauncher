namespace ScarlettLauncher.Services;

public sealed record CharacterPreset(
    string Id,
    string LabelEn,
    string LabelEs,
    string LabelPt,
    string ModelHash);

/// <summary>
/// Clean-room catalog of verified Build 1.0.2.1 non-protagonist online character presets.
/// </summary>
public static class CharacterCatalog
{
    public static IReadOnlyList<CharacterPreset> BuiltInPresets { get; } =
    [
        new("auto", "Auto · Random Vice Citizen", "Auto · Ciudadano aleatorio", "Auto · Cidadão aleatório", "auto"),
        new("citizen_a", "Marco · Vice Citizen A (Verified)", "Marco · Ciudadano Vice A (Verificado)", "Marco · Cidadão Vice A (Verificado)", "0x3D4B2FC9141785F8"),
        new("citizen_b", "Elena · Vice Citizen B (Verified)", "Elena · Ciudadana Vice B (Verificada)", "Elena · Cidadã Vice B (Verificada)", "0xAC9A0A25B567AAB7"),
        new("citizen_c", "Dante · Vice Citizen C (Verified)", "Dante · Ciudadano Vice C (Verificado)", "Dante · Cidadão Vice C (Verificado)", "0x3B629271B16A085E"),
    ];

    public static string ResolveLabel(CharacterPreset preset, string? langCode)
    {
        string code = (langCode ?? "").Trim().ToLowerInvariant();
        return code.StartsWith("es", StringComparison.Ordinal) ? preset.LabelEs : code.StartsWith("pt", StringComparison.Ordinal) ? preset.LabelPt : preset.LabelEn;
    }

    public static string NormalizeModelSelection(string? raw)
    {
        string trimmed = (raw ?? string.Empty).Trim();
        if (string.IsNullOrWhiteSpace(trimmed) || trimmed.Equals("auto", StringComparison.OrdinalIgnoreCase))
            return "auto";
        return trimmed;
    }
}
