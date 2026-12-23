# Scarlett Launcher v2.5.29

Incluye ScarlettNet v2.33.0. Corrige lo que falló en la primera partida entre dos personas con la sincronización total. Todos los jugadores necesitan esta versión, y el servidor la v2.5.25.

## Corregido

- **Coches que explotaban sin parar.** Con `/fullsync on`, la copia del coche de otro jugador nacía con el depósito a cero y explotaba al momento, una y otra vez. El fallo era nuestro: el juego mide la salud de un vehículo de 0 a 1 y el plugin la escribía de 0 a 1000. Además, la explosión de una copia ya no se envía a los demás, y si una copia se rompe varias veces seguidas tarda cada vez más en rehacerse.
- **Daño a los coches de otros.** Por la misma escala, los golpes y disparos contra el coche de otro jugador no contaban y los daños leves se veían como graves. Ahora cuentan, y si lo destruyes explota para todos.
- **Ropa distinta.** Se enviaba la ropa guardada en el armario, no la que llevaba puesta el personaje. Ahora se envía la que lleva. Al vestir la copia se comprueba el resultado y se reintenta si falta algo. La ropa que guardaste para Jason o Lucia se te vuelve a poner al entrar.
- **Jugadores que se pasaban de largo y volvían de un tirón.** Con `/fullsync on`, la copia frena cuando frena su jugador, corrige los últimos centímetros despacio y no sigue corriendo si la red se corta. También gira antes, salta donde saltó su jugador y sigue mejor hacia dónde apunta.
- **No verse al entrar.** Pulsar dos veces en entrar podía dejar guardada una sesión que ya no valía. Ahora solo hay una entrada a la vez.
- **Scripts:** la salud del motor, la carrocería y el depósito va de 0 a 1000, como en FiveM.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 54 de 54, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con clientes simulados, pérdida y retardo |
| Estas correcciones en partida | Pendiente |
