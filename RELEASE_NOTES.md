# Scarlett Launcher v2.6.1

Incluye ScarlettNet v2.38.0. Arreglos tras la cuarta partida entre dos (25 de diciembre). Usa la misma versión en todos los PCs, con el servidor v2.6.1.

## Arreglado

- **Saltar sin moverse:** el otro jugador se veía saltar hacia delante y volver de golpe a su sitio. Ahora sube y baja donde está.
- **Correr:** la copia de otro jugador ya no se para un instante al corregir su posición ni en los giros pequeños.
- **NPC con el mismo aspecto:** llevan el vestuario exacto de su original, también los que van en coche. Antes acertaba la mitad y los sentados no se vestían.
- **Tráfico en autopista:** se crean hasta tres coches a la vez, primero los que vienen de frente, y los rápidos se actualizan 20 veces por segundo en vez de 10.
- **Conductores:** cada coche del tráfico lleva el suyo también con la calle llena.

## Nuevo

- **Registro del mundo**, en `mods\scarlett_world.jsonl`: cada coche, NPC y acción, con la hora del servidor, la distancia y el motivo. Distingue lo que crea el juego, lo que llega de otros y lo que se borra. Va en el ZIP de logs, hasta 48 MB por archivo.
- `tools/logs/cruzar.py` lee juntos los ZIP de cada PC y el del servidor y dice en qué no coincidieron.

## English

Use the same version on every PC, with server v2.6.1. Tested without the game: with the real server and an invented world.

- Fixed: a player who jumped on the spot was seen jumping forward and snapping back.
- Fixed: running copies no longer stop for a moment when their position is corrected.
- Fixed: pedestrians and drivers wear the exact outfit of the original.
- Better: traffic at highway speed appears earlier, what comes towards you goes first, and it is updated 20 times per second.
- New: a log of everything that appears and disappears, with times and distances, included in the exported ZIP.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 63 de 63, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, 12 ensayos con pérdida y retraso |
| Validado en partida | Pendiente |
