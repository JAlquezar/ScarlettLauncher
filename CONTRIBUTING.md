# Contributing

Thank you for helping. For a small fix, open a pull request. For something big, open an issue first, so that nobody works for nothing.

## Where help is most useful

Most of what is new has passed its tests without anybody seeing it in the game yet. For these you do not need to write code:

- **Play and tell.** Join a server with a friend and try what the last [release notes](RELEASE_NOTES.md) say that nobody has played. Tell us in [Discord](https://discord.gg/QuKAtzvj3Q) what happened, good or bad, with the ZIP of logs that the launcher makes (Settings, "Diagnostics & logs"). There are also test sessions there.
- **Portuguese.** Nobody who speaks it has read `locales/pt.json` yet. Correct what sounds wrong.
- **Another language.** You do not need to build anything: [locales/README.md](locales/README.md) says how.
- **Your PC.** Say which port, graphics card and version of Windows you have, and how it goes. Linux with Proton too.

## Build and test

You need Windows 10 or 11 and the .NET 8 SDK. For the native part, also Visual Studio 2022 or its Build Tools, with "Desktop development with C++". You do not need the game.

```powershell
powershell -ExecutionPolicy Bypass -File native/ScarlettNet/build.ps1
powershell -ExecutionPolicy Bypass -File native/ScarlettNui/build_nui.ps1
powershell -ExecutionPolicy Bypass -File native/ScarlettOpus/build_opus.ps1
powershell -ExecutionPolicy Bypass -File native/ScarlettNet/selfcheck.ps1
dotnet test tests/ScarlettLauncher.Tests/ScarlettLauncher.Tests.csproj -c Release
powershell -ExecutionPolicy Bypass -File tools/check-repo.ps1
```

The native files are not in git, and a few tests fail until you build them. `scarlett_script.dll` comes from [ScarlettServer](https://github.com/JAlquezar/ScarlettServer): `native/ScarlettScript/build_script.ps1 -CopyToDir <folder of the launcher>\plugins`.

## Rules

- No NuGet packages in the launcher, and no C# file over 400 lines, tests aside.
- Text that people see goes in `locales/en.json`, `locales/es.json` and `locales/pt.json`, with the same keys.
- Never guess an address or the arguments of a function of the game. Check them in version 1.0.2.1 and say how.
- A change in the network messages also changes [ScarlettServer](https://github.com/JAlquezar/ScarlettServer), with the same test vectors in both.
- Add a test for what you change. Say what you tried in the game, and what you could not try.
- Write your own code. Do not paste or translate code from projects with another license (FiveM, GPL and AGPL projects and others). If you take an idea, a value or a library from somewhere, add a line to `NOTICE.md`.
- No files of the game, keys, or data of real people, also not in tests and pictures.
- Security problems do not go in a pull request: see [SECURITY.md](SECURITY.md).

Your contribution is published under the license of this repository, [Apache-2.0](LICENSE).
