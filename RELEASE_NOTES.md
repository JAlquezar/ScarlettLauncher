# Scarlett Launcher v2.6.0

Incluye ScarlettNet v2.37.0. Páginas dentro del juego y scripts de FiveM y de VI-MP. Usa la misma versión en todos los PCs, con el servidor v2.6.0.

## Nuevo

- **Páginas (NUI):** los recursos del servidor pueden abrir menús, paneles y pantallas de carga hechos en HTML. Corren en un programa aparte, `ScarlettNui.exe`, que el launcher instala junto al plugin: si una página falla, el juego sigue.
- **Mayús+Escape** devuelve siempre el control, también si el recurso se ha quedado parado.
- **Cola y formularios antes de entrar:** el launcher enseña los mensajes del servidor y las preguntas que haga.
- **Más funciones para los scripts:** unas 2.000 del juego, antes 357, y las de FiveM y VI-MP para crear cosas, dibujar, cambiar la ropa, la voz y Discord.
- **El chat sugiere las órdenes** de los recursos mientras escribes.
- **`/keys` y `/bind`** enseñan y cambian las teclas de los recursos.
- **Discord:** un servidor puede enseñar en tu perfil que juegas en él. Se apaga en el juego con `/discord off`.

## Cambia

- **Con mala conexión, menos retrasos largos:** un mensaje que se pierde varias veces seguidas se repite antes. Medido sin el juego, con un 10 % de pérdida: el peor retraso baja de 3,5 a 1,4 segundos.
- **Conductores de pie sobre su coche:** con mala conexión podía faltar el dato de quién va en cada asiento. Ahora se repite más veces y, mientras no llega, quien va solo en un coche del tráfico se sienta a conducir.

## Seguridad

- Cada página solo ve los archivos de su recurso. No puede abrir otra dirección, descargar archivos ni leer lo de otro recurso.
- Los scripts no pueden usar direcciones de memoria ni las 45 funciones que cuelgan el juego, tocan la partida guardada o abren servicios de Rockstar.

## Qué hace falta

- WebView2 de Microsoft para las páginas. Windows 10 y 11 lo traen; si falta, el launcher ofrece instalarlo. Sin él, los recursos funcionan sin páginas.

## English

Use the same version on every PC, with server v2.6.0. Tested without the game: with the real server, the real script engine and a real browser process.

- New: servers can show web pages in the game (menus, panels, loading screens). They run in a separate program, so a broken page does not close the game.
- New: Shift+Escape always gives the control back to you.
- New: queues and questions before joining, shown by the launcher.
- New: scripts can use about 2,000 functions of the game, up from 357, and most of the ones of FiveM and VI-MP.
- New: chat suggestions, and `/keys` and `/bind` to see and change the keys of the resources.
- Pages cannot leave their own resource, and the server can turn them off with `/nui off`.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 63 de 63, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con 53 recursos ajenos |
| Validado en partida | Pendiente |
