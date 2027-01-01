# Two games in one PC

En español: [DOS_JUEGOS.md](DOS_JUEGOS.md)

To see how another player sees you, without another person or another PC, Scarlett can open a second game. It enters your server as somebody else, with its own name, key and character.

## What it needs

| | |
|---|---|
| Memory | About 18 GB more for the second game, counting the page file. With 32 GB of RAM the page file that Windows makes is enough. With 16 GB, make it of 40 GB or more and close everything else |
| Disk | A copy of the port, of some hundreds of megabytes. The shaders are the same for both games and are not copied |
| Port | Any that loads the mods from its own folder. Victory and its family read them from one fixed folder, so they cannot |

The page file is in **Settings > System > About > Advanced system settings > Performance > Advanced > Virtual memory**.

## How to do it

1. Start your server, and enter with your game as always.
2. In the launcher, go to **Settings > Hardware, Saves & Menu** and press **Open a second game**. It says how much memory is free now.
3. A second Scarlett opens. The first time it copies the port, and says so at the bottom. Wait until it says that it is ready.
4. Choose your server there and press **Connect & Play**. The game opens in a small window.

The second Scarlett is a launcher like the other, with its own settings. It always uses the game and the port of the first one, and copies the port again when you update it.

## What to know

- Each game only hears the keyboard when its window is in front. A controller is heard by the port, and both games may move with it: use the keyboard.
- The microphone is the same for both. Turn the voice off in one, or you will hear yourself.
- Close the second game and the second Scarlett before updating the launcher or the port.
- Mods that you installed by hand are not copied. Those that the server asks for are downloaded as for anybody.

## If something goes wrong

| What you see | What to do |
|---|---|
| A game closes, or Windows says that there is little memory | There is no room for both: close other programs or make the page file bigger |
| The second game takes minutes at the beginning | It is preparing shaders. In the second Scarlett, **Settings > General & Display**, leave **Lazy Pipelines** on |
| The first player is thrown out when the second enters | Both have the same key. Close the second Scarlett, delete `%LOCALAPPDATA%\ScarlettLauncher\profiles\second\identity_ed25519.json` and open it again |
| You want to start again | Close it and delete `%LOCALAPPDATA%\ScarlettLauncher\profiles\second`. Nothing of the first player is there |

This has been tried by others with the port VODKA. With Scarlett it is not tried in the game yet.
