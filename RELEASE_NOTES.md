# Scarlett Launcher v2.27.0

El menú para crear el personaje ya sale siempre, y la policía te deja marchar después de detenerte. Lleva ScarlettNet v2.59.0 y se usa con Scarlett Server v2.33.0, que trae el menú nuevo.

## Arreglado

- **Atrapado en la azotea sin menú.** El menú se pedía una sola vez, y se perdía si el juego aún no podía dibujarlo o si su ventana se ocultaba un momento. Ahora está abierto mientras estás en la azotea, y vuelve solo.
- **Cambiar de servidor desde la azotea** te saca de ella antes de entrar en el siguiente.
- **Detenido una y otra vez.** Después de una detención quedas suelto, sin esposas, y los agentes no te persiguen durante ocho segundos. Un servidor puede dar más.

## Nuevo

- **F3 abre el menú nuevo del personaje** en los servidores que lo tienen. Si otro recurso del servidor usa F3, se abre con `/character`.
- **Jason y Lucia son los del juego** cuando un recurso los pide. Antes salía una copia con otra ropa.

## English

- The character menu is always there on the rooftop, also when the game is slow to draw it or its window was hidden for a moment.
- Going to another server from the rooftop takes you out of it first.
- After an arrest you are free, without handcuffs, and the police leave you alone for eight seconds.
- F3 opens the new character menu on servers that have it, and Jason and Lucia are the ones of the game itself.
- Not played in GTA VI yet. Use it with Scarlett Server v2.33.0.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | 341 de 341 |
| Comprobaciones nativas | Todas, con el menú nuevo en el motor de páginas real |
| Validado en partida | Pendiente |
