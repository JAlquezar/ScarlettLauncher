# Scarlett Launcher v2.5.28

Incluye ScarlettNet v2.32.0. Funciona con Scarlett Server v2.5.15 y posteriores. Lo nuevo necesita la v2.5.24, y solo actúa si el servidor lo enciende con `/fullsync on`.

## Sincronización total

- **Los demás jugadores hacen en tu pantalla lo que hacen en la suya:** saltar, trepar, nadar, bucear, cubrirse, agacharse, recargar, pelear cuerpo a cuerpo, asomarse por la ventanilla y disparar.
- **La policía y los demás personajes** apuntan, disparan y golpean igual en todos los PCs, y pueden herir a cualquier jugador.
- **Explosiones, granadas, cohetes y objetos rotos** se ven en el mismo sitio para todos, una sola vez.
- **Los vehículos** tienen las mismas puertas, ventanillas, luces, techo, suciedad y fuego para quien va dentro y para quien mira. Un coche destrozado lo está para todos.
- Lo que hace la copia de un jugador en tu PC es solo imagen: el daño lo decide la partida de quien ataca y llega una sola vez.
- No se sincronizan todavía la forma exacta de las abolladuras, las armas en el suelo ni los gestos por animación.

Cada función del juego que usa está comprobada contra la build 1.0.2.1, y se vuelve a comprobar antes de usarla. Si una no está donde debe, se desactiva sola y queda escrito en el registro.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 53 de 53, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con 10 % de pérdida y 100 ms de retardo |
| Lo nuevo de esta versión en partida | Pendiente |
