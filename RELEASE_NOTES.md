# Scarlett Launcher v2.20.0

Menos cierres del juego, choques sin la cámara lenta, letras más grandes, noticias en la lista de servidores y gestos para dos. Trae ScarlettNet v2.54.0. Úsalo con Scarlett Server v2.25.0.

## Nuevo

- **El juego debería cerrarse menos.** Protegemos 23 sitios más, 26 en total, donde GTA VI podía usar algo que ya no estaba y cerrarse. El registro dice cuál fue.
- **Chocar ya no te quita la cámara.** En un servidor los demás siguen moviéndose, y esa escena te dejaba sin ver.
- **Letras más grandes** en el menú, el chat, los avisos y los menús de los servidores: F1 > Ajustes. Las páginas propias de un servidor pueden no seguirlo.
- **Noticias y servidores que se están llenando** en la lista de servidores, también en orden de los que suben.
- **Entrar por IPv6**, sin elegir nada.
- **Gestos para dos, los bancos de la ciudad y la ropa de GTA VI** en los servidores que lo tengan.

## Cambia

- **Si falta WebView2**, lo que usan las páginas dentro del juego, el launcher lo instala solo. Antes preguntaba. Comprueba que el archivo lo firma Microsoft.

## Si algo falla

| Para | Haz |
|---|---|
| Que vuelva la cámara de los choques | `/fullsync crashcam off` en la consola del servidor |
| Lo demás | La lista está en las notas de Scarlett Server v2.25.0 |

## English

- The game should close less: 26 places where GTA VI could use something that was already gone are covered, and the log says which one it was.
- A crash no longer takes your camera away while you play with others.
- Bigger letters in the menu, the chat and the menus of a server. News and the servers that are filling up in the server list.
- Gestures for two, the benches of the city and clothes of GTA VI in the servers that have them, and joining by IPv6.
- None of this has been played in GTA VI yet. Use it with Scarlett Server v2.25.0.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | 316 de 316, y las comprobaciones en un juego simulado |
| Validado en partida | Pendiente |
