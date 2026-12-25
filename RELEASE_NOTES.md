# Scarlett Launcher v2.5.34

Incluye ScarlettNet v2.36.0. Corrige lo que salió en la tercera partida entre dos. Usa la misma versión en todos los PCs, con el servidor v2.5.29.

## Nuevo

- **"Desconectarse" y "Salir del juego" en el menú de pausa**, debajo de Ajustes, con una pantalla de confirmación. "Desconectarse" solo sale si estás en un servidor. Se ven con la sincronización total encendida (`/fullsync on`).
- Al salir, el servidor lo sabe al momento y los demás dejan de verte enseguida.

## Corregido

- **Un cierre del juego** al leer la dirección de un vehículo que no la tiene.
- **Correr:** la copia arrancaba andando y volvía a empezar una y otra vez. Ahora corre desde el principio.
- **Salto:** sube lo mismo que su jugador, y el salto corriendo se hace corriendo.
- **Armas:** se ve cómo se sacan y se guardan. Al apuntar, la copia recibía por error la orden de huir de ese punto; por eso no apuntaba bien ni disparaba parada.
- **Peleas:** la copia guarda el arma antes de pegar, y repite el golpe si no ha salido.
- **Luces de los coches:** las del tráfico las ve todo el mundo, con cortas, largas e intermitentes de verdad. La tecla de las luces vuelve a funcionar aunque el juego no responda.
- **Tráfico:** caben muchos más coches de los demás en una calle llena. Un coche que se rompía solo una y otra vez queda protegido.
- **Peatones que huyen:** corren por el mismo sitio en todos los PCs.

## English

Fixes from the third session between two players, and two new entries in the pause menu. Use the same version on every PC, with server v2.5.29. Tested with simulated clients, not yet in a real session.

- New: "Disconnect" and "Quit game" in the pause menu, under Settings, when full synchronization is on.
- Fixed: a crash when reading the steering of a vehicle that has none.
- Fixed: other players run, jump, aim, shoot and draw their weapons much closer to what they really do.
- Fixed: car lights are seen by everybody, and the lights key works again.
- Fixed: many more cars of the traffic are shared on a busy street.
- Fixed: pedestrians that run away take the same way on every PC.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 58 de 58, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con clientes simulados, pérdida y retardo |
| Estos cambios en partida | Pendiente |
