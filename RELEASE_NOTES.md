# Scarlett Launcher v2.11.1

Los recursos escritos en JavaScript se ejecutan en tu juego. Incluye ScarlettNet v2.46.0. Úsalo con Scarlett Server v2.16.1.

## Nuevo

- **JavaScript en los recursos del servidor.** Puede ir en el mismo recurso que Lua, y usa las mismas funciones, páginas y teclas. Tiene los mismos límites de memoria y de tiempo, y no puede tocar tus archivos ni abrir conexiones.

## Arreglado

- Si el servidor tardaba más de 4 segundos en contestar una vez, el launcher dejaba de vigilar la sesión: ya no veía avisos, expulsiones ni que habías salido desde el juego.
- Al salir desde el menú del juego, el launcher lo nota enseguida aunque el servidor no conteste.

## Si algo falla

El dueño del servidor lo apaga desde su consola con `/js off`, sin reiniciar.

## English

- Resources written in JavaScript run in your game, next to the ones in Lua.
- They have the same limits of memory and time, and cannot touch your files or open connections.
- The owner of the server can turn it off with `/js off`.
- Fixed: one slow answer of the server made the launcher stop watching the session.
- It has not been checked in a game yet.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 72 de 72, y las comprobaciones nativas |
| Validado en partida | Pendiente |
