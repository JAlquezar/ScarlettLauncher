# Scarlett Launcher v2.14.0

Entras al servidor sin tener que hacer clic, y ves de verdad cuánto falta. Incluye ScarlettNet v2.49.0. Úsalo con Scarlett Server v2.20.0.

## Nuevo

- **El juego pasa solo de su pantalla de título** cuando entras a un servidor. Antes esperaba un clic que la pantalla de carga tapaba.
- **La carga avanza poco a poco.** Aprende lo que tarda tu PC: la segunda vez que entras acierta más que la primera.
- **El dinero del juego puede ser el del servidor.** Lo que cobra una tienda, un taller o un cajero sale de ahí. Al salir del servidor, el juego recupera el suyo.

## Arreglado

- **F2 no se veía:** la lista de jugadores, y todo lo que dibujaba el launcher, quedaba debajo del juego.
- **Las armas no se daban:** GTA VI las llama de otra forma. Ahora valen los nombres de siempre y los de FiveM.
- La tienda antigua de F11 ya no sale en los servidores que tienen su propio dinero.

## Si algo falla

El dueño del servidor lo apaga desde su consola:

| Para | Haz |
|---|---|
| Que el juego espere en su título | `set scarlett_autostart off` |
| Que el juego use su propio dinero | `setr scarlett_game_money off` |

## English

- You no longer have to click to get into a server: the game passes its title screen by itself.
- The loading screen now moves little by little, and learns how long your PC takes.
- What the shops, the workshops and the cash machines of the game charge can come out of the money of the server.
- F2 and everything else that the launcher draws is seen over the game again.
- Weapons are given again: the names of always, and the ones of FiveM.
- None of this has been checked in a game yet.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 72 de 72, y las comprobaciones nativas |
| Validado en partida | Pendiente |
