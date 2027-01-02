# Privacy: what Scarlett sends, to whom, and how to turn it off

En español: [PRIVACIDAD.md](PRIVACIDAD.md)

This page is for whoever plays with Scarlett Launcher. Whoever hosts a server also has [the one of the server](https://github.com/JAlquezar/ScarlettServer/blob/main/docs/PRIVACY.md).

In short: there are no accounts, no ads and no usage statistics. The launcher downloads lists and updates, and it gives your name and your identity to the server that you join. Any place that it connects to sees your IP address, as with any web page.

## When you open the launcher

| Where | What for | What it sends | How to turn it off |
|---|---|---|---|
| `github.com` and its addresses (`api.github.com`, `raw.githubusercontent.com`) | New versions of the launcher, lists of ports and mods, new versions of the ports that you have | The name and version of the launcher | Updates of the launcher: **Settings**, "Check for launcher updates on startup". The rest has no switch |
| `scarlett-api.jalquezar.com`, the hub of Scarlett | List of public servers (again each minute while you look at that page), lists of ports and mods, notices and the current `ScarlettNet.asi` | The name and version of the launcher. Not your name or your identity | It has no switch. With another address in "Address of the list of servers", it uses that hub |
| Each server of your list | To show how many players there are, how far it is and whether you can enter. It asks at its web port and at the port of the game | Nothing else, but whoever runs it can see that your IP address asked | **Settings**, "Ask each server of the list how far it is". Then only the servers that you added are asked, and the others when you look at them |
| The hub of Scarlett, when you enter **with a code** | So that the server and your PC find each other although neither has ports open | The code, your address in the Internet and the ones of your house, with a port. The hub gives them to that server and forgets them: the ones of your house, only if the server is in it | Nothing is sent if you enter with the address |
| `stun.cloudflare.com` and `stun.l.google.com`, when you enter **with a code** | To know with which address the Internet sees you | A question without data. They see the address that it comes from, as any page that you visit | They are not asked if you enter with the address |
| `portwatch-vi.xyz` | Ranking of the ports, again each minute while you look at that page | The name and version of the launcher | It has no switch |

Some ports are published in other places (`victorybogdy.xyz`, `radicle.network` or the one that you add). The launcher asks there when it looks for their versions.

## When you join a server

The server receives, and its owner can keep:

- Your name, colour, description and character, as you wrote them in your profile.
- Your player id and your public key. They were made at random in your PC, and say that you are the same player as the last time. The private key stays in your PC.
- The list of mods that you have installed in that port, and the password of the server if it has one.
- Your IP address.
- While you play: what your character does, what you write in the chat and, while you talk, your voice. The server passes the voice on to the others and does not record it.

Each server is run by its owner, with their own rules, and can add programs of its own ("resources"). Those programs know your name, your identity and your IP address. Their pages can also connect to other places of the internet, which then see your IP address. They cannot reach the devices of your home or your own PC while "Keep the pages of a server out of your home network" is on, which is how it comes.

To have a new identity, close the launcher and move the files `identity_ed25519.json` and `config.json` out of `%LOCALAPPDATA%\ScarlettLauncher`. Both go together, and the second one also has your settings. The servers will take you for another player, and what you had in them stays with the old one.

## Only if you ask for it

- **Components of a port** (DLSS, FSR, SDL and others): from `github.com` and `api.nuget.org`.
- **WebView2**: from Microsoft (`go.microsoft.com`), if it is missing and you say yes. It is part of Windows, and its privacy is that of Microsoft.
- **Discord**: with "Discord Rich Presence" on, the launcher tells the Discord of your PC what you are playing. It comes turned off.
- **Logs**: "Export Logs" makes a ZIP in your PC, without keys or passwords. It is not sent anywhere: you decide whom to give it to. It does have your name and the addresses of the servers.

## What stays in your PC

Your settings, profile, favourite servers and identity are in `%LOCALAPPDATA%\ScarlettLauncher`. The passwords of servers that you chose to remember are encrypted with your Windows user. Nobody else has a copy, so if you delete that folder they are gone. The ports that you installed and their saved games can be in there too.

The ports and the game are programs by others, and this page does not speak for them.
