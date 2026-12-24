# Scarlett Launcher v2.5.31

Incluye ScarlettNet v2.35.0. Para la sincronización total, todos los jugadores necesitan esta versión y el servidor la v2.5.27: las anteriores entran y juegan, pero sin ella.

Arregla lo que falló en la última partida entre dos. Todo lo de sincronización está dentro de `/entities` y `/fullsync`, que se encienden en el servidor y siguen apagados por defecto.

## Corregido

- **Armas a pie.** Con la v2.5.30 y `/fullsync on`, el arma desaparecía de la mano al sacarla. Era un fallo nuestro de esa versión.
- **Correr.** La copia de un jugador que corría en línea recta daba un tirón cada pocos segundos. Ahora recupera el retraso poco a poco y sin dejar de correr. Si se le ven mal las piernas, se apaga con `/fullsync running off` en el servidor.
- **Saltar.** El salto se cortaba a medias y se veía como una subida y una bajada de golpe. Ahora se ve entero, parado y corriendo.
- **Puñetazos.** Los golpes seguidos se ven con su animación, quien recibe uno se tambalea sin que nada lo corte, y encajar un golpe ya no se repite como si lo diera.
- **Explosiones de un coche dañado.** El humo de su motor se repetía en el otro PC como una explosión real cada pocos metros.
- **Tráfico.** Los conductores siguen su camino cuando un coche pasa de un PC a otro. Antes salían del coche y este se retiraba al rato. También se comparte desde más lejos.
- **El coche del tráfico al que te subes** se comparte al momento. Antes podía tardar varios segundos en existir para los demás.
- **Coches que se arreglaban solos** por un instante al recibir una abolladura.

## Nuevo

- **Diagnóstico de tirones.** El log del plugin dice cuánto se ha parado el juego entre dos imágenes y cuánto de ese tiempo es del plugin, y en qué.
- Escribir los registros le quita menos tiempo al juego.
- Los cortes de red ya no se cuentan cuando estás solo en el servidor.

## English

Every player needs this version, and the server needs v2.5.27. The synchronization is turned on by the server and is off by default. Tested with simulated clients, not yet in a real session.

- Fixed: with the full synchronization on, v2.5.30 took the weapon out of your hand.
- Fixed: other players running in a straight line jerked every few seconds.
- Fixed: jumps of other players were cut halfway.
- Fixed: combos and reactions to punches are now seen properly.
- Fixed: a smoking engine was seen as real explosions by the others.
- Traffic drivers go on driving when their car changes hands, and traffic is shared from farther away.
- The plugin log now shows stutters, and how much of each one comes from the plugin.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 54 de 54, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con clientes simulados, pérdida y retardo |
| Estos cambios en partida | Pendiente |
