# Ports that you already have

En español: [PORTS_INSTALADOS.md](PORTS_INSTALADOS.md)

If a port is already on your PC, Scarlett uses it where it is. Nothing is copied, and its shaders and saves are the ones you had.

## How it finds them

When it opens, Scarlett looks in:

- The list of installed programs of Windows.
- The settings of other port launchers, which say where the port, its shaders and its saves are.
- The usual folders in `%LOCALAPPDATA%` and `%APPDATA%`, the Desktop, Downloads, the folder of the game and the one that has it.

What it finds is in **Ports > Import**. If yours is somewhere else, write its folder there and press **Use it where it is**.

To turn the search off, clear "Look for ports already on this PC when Scarlett opens" on that same page.

## What it does with them

- It puts `ScarlettNet.asi` and the files of the session in the mods folder of that port. Mods that you install from Scarlett go there too.
- It starts the port with the same folders of shaders, saves and mods that it used before.
- It does not update, repair or delete it. Use the launcher it came with for that.
- What you play in servers is saved apart, in the folder of Scarlett.

**Stop using this one** leaves its folder as it is, and Scarlett does not take it again by itself.

## Which ones it knows

| Port | What to know |
|---|---|
| Every port of the **Ports** list | As if Scarlett had installed it, except for updates |
| MiniXS | Started with `play` |
| Jaxe | Opens with its own program |
| ReVIctory | Loads mods only if asked when it starts, and Scarlett asks |
| Victory, OceanDrive, FoxHound, kilo-nvidia | Mods in `%LOCALAPPDATA%\victory\mods`, not beside the program |
| Another one derived from Larp | If its program says that it runs the game |

None of the four rows from MiniXS to Victory has been tried with Scarlett yet.

Some programs say nothing about loading mods. Scarlett warns you, because without mods the game opens but does not enter the server.

## Linux, with Proton

**Nobody in Scarlett has tried this.** This is how it should work, and it may fail. Players of another project say that VODKA loads its mods under Proton without extra options.

1. Add `ScarlettLauncher.exe` to Steam as a game that is not from Steam, and choose a recent Proton in its compatibility options.
2. Scarlett and the port have to be in the same Proton prefix, because they share `%LOCALAPPDATA%`. The simplest way is to install the port from Scarlett.
3. If you already have the port in a folder, write it in **Ports > Import**. Linux folders are seen from disk `Z:`, for example `Z:\home\you\vodka`.
4. If the window of Scarlett is black, add `--software-render` to its launch options.

What is most likely to fail is the pages that servers show on the screen: they need Microsoft WebView2 inside the prefix. If you try it, tell us how it went in an [issue](https://github.com/JAlquezar/ScarlettLauncher/issues), with your distribution, your Proton version and your port.
