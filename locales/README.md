# Scarlett Launcher — Community Translations (i18n)

Scarlett Launcher uses flat JSON language packs so anyone in the community—or any AI assistant—can add a new language in minutes without recompiling the app.

## How to Add a New Language

1. Copy [`en.json`](en.json) (or click **Settings → Export EN template** in the launcher) and rename it using a standard language code, e.g.:
   - `fr.json` (French)
   - `de.json` (German)
   - `pt-PT.json` (Portuguese - Portugal: the one of Brazil comes with the launcher, as `pt`)
   - `it.json` (Italian)
   - `pl.json` (Polish)
2. Update the `_meta` header:
   ```json
   "_meta": {
     "code": "fr",
     "name": "French",
     "nativeName": "Français",
     "authors": "YourName"
   }
   ```
3. Translate only the **values** inside `"strings"` (never rename the `"str.*"` keys, and keep format placeholders like `{0}`, `{1}` intact).
4. **Test immediately without rebuilding:** drop your file into either:
   - `<ScarlettLauncherFolder>\locales\<code>.json`, or
   - `%LOCALAPPDATA%\ScarlettLauncher\locales\<code>.json`
   Then click **Reload languages** in Settings and select your language—the UI switches live! Any missing keys automatically fall back to English.
5. **Share with everyone:** open a Pull Request adding `locales/<code>.json` to [JAlquezar/ScarlettLauncher](https://github.com/JAlquezar/ScarlettLauncher).

## Prompt for AI Translators

> Translate the values of `"strings"` in `en.json` into `<TARGET_LANGUAGE>`. Keep every JSON key unchanged, preserve `{0}` / `{1}` placeholders and `\n` line breaks, update `_meta` (`code`, `name`, `nativeName`), and return valid UTF-8 JSON.
