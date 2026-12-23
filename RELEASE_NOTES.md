# Scarlett Launcher v2.5.27

Incluye ScarlettNet v2.31.0. Necesita servidores con Scarlett Server v2.5.15 o posterior. Lo nuevo necesita la v2.5.23, y solo actúa si el servidor lo enciende.

## Scripts de los servidores

- **Los recursos pueden tener parte de cliente.** Se descargan al entrar, sin instalar nada. Cada archivo se comprueba con su huella: si alguien lo cambia por el camino o en el disco, no se ejecuta.
- **Corren en una caja cerrada:** sin acceso a tus archivos, a tus programas ni a la red, con límites de memoria y de tiempo. Un script que se bloquea se para solo y el juego sigue.
- Pueden usar 357 funciones del juego. Cada una está comprobada contra la build 1.0.2.1, y se vuelve a comprobar antes de usarla.
- Sus mensajes salen en el chat, y sus comandos se escriben ahí con `/`.
- Al salir del servidor se paran todos.

## Conexión

- **Cifrado AES-GCM** cuando el servidor lo pide, sin desconectar. Con un servidor anterior todo sigue igual.
- Varios mensajes viajan en un mismo paquete si el servidor lo activa.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 53 de 53, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con 10 % de pérdida y 100 ms de retardo, también con un cliente anterior entre los nuevos |
| Lo nuevo de esta versión en partida | Pendiente |
