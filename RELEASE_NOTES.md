# Scarlett Launcher v2.18.0

Entras con un código, cambias de servidor sin salir del juego y la ciudad es igual para todos. Trae ScarlettNet v2.52.0. Úsalo con Scarlett Server v2.23.0.

## Nuevo

- **Entrar con un código.** Escríbelo donde antes iba la dirección. El launcher busca el servidor y abre el camino. Tiene que seguir abierto mientras juegas: si lo cierras, te avisa.
- **Menú de Scarlett dentro del juego, con F1:** servidores, partida rápida, ajustes, teclas y consola. Necesita el launcher abierto.
- **Permiso antes de descargar.** Ves cuánto ocupa lo que pide un servidor y decides.
- **Vuelves solo** cuando el servidor se reinicia.
- **Dos juegos en un PC.** En Ajustes, "Abrir un segundo juego". La guía está en `docs/DOS_JUEGOS.md`.
- **Una cámara baja del cielo** al entrar. Se corta al andar.
- **La misma ciudad:** semáforos, clima, puertas, radio de los coches y la gente de la calle se ven igual en todos los juegos.
- **Gestos, gente a cuestas y armas guardadas** se ven en los demás, y también el móvil en su mano.
- **Lo que añaden los recursos:** objetos, luces, sonidos desde su sitio, dibujos en el móvil y en el mapa, fotos y pantallas en la calle.
- **`/hidehud`** elige qué paneles del juego se ven.

## Cambia

- **La entrada va cifrada** y comprueba que el servidor es el que dice ser antes de enviar nada.
- **Con mala línea** lo importante llega antes.
- **Una página que se queda en blanco** devuelve el teclado a los 5 segundos.

## Arreglado

- Los objetos de la calle que se rompen o se empujan no se encontraban nunca. Ahora los ven todos.
- Quien cambiaba de dimensión seguía medio minuto de pie en el juego de los demás.

## Si algo falla

| Para | Haz |
|---|---|
| Que F1 no abra el menú | `/menu off` en el chat del juego |
| Entrar sin la cámara del cielo | `setr scarlett_sky off` en la consola del servidor |
| Bajar o quitar los sonidos de los recursos | `/sounds 50` o `/sounds off` en el chat del juego |
| Que los recursos no hagan fotos | `/photos off` en el chat del juego |
| Quitar las pantallas o los mapas de objetos | `/screens off` o `/maps off` en el chat del juego |
| Lo demás | Se apaga en la consola del servidor. La lista está en las notas de Scarlett Server v2.23.0 |

## English

- Join with a code: type it where the address goes, and keep the launcher open while you play.
- F1 opens the Scarlett menu inside the game: servers, settings, keys and console.
- You are asked before a server downloads anything, and you return by yourself when it restarts.
- Traffic lights, weather, doors, car radios and the people of the street look the same for everybody.
- Gestures, carried people, holstered weapons and the phone in the hand are seen on the others.
- None of this has been played in GTA VI yet. Use it with Scarlett Server v2.23.0.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | 297 de 297, y las comprobaciones en un juego simulado |
| Validado en partida | Pendiente |
