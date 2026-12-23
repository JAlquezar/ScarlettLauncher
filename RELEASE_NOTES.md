# Scarlett Launcher v2.5.26

Incluye ScarlettNet v2.30.0. Necesita servidores con Scarlett Server v2.5.15 o posterior. Los menús sin pausa necesitan la v2.5.22.

## Menús sin pausa, si el servidor los enciende

- **El menú del juego se abre con teclado y con cualquier mando, y el mundo sigue.** Puedes cambiar gráficos y controles o mirar el mapa sin quedarte congelado para los demás.
- **Nada ralentiza el mundo.** La rueda de armas y el mapa funcionan, pero a velocidad normal.
- **La habilidad especial (Bloq Mayús, o los dos sticks) queda desactivada** durante la sesión.
- La interfaz de Scarlett se oculta mientras el menú está abierto.
- El menú sigue siendo el del modo historia. No cargues partidas ni inicies misiones desde él dentro de un servidor.

La opción está apagada por defecto. Con ella apagada, el menú se comporta como hasta ahora.

## Con el registro de entidades encendido

- **Los coches lejanos ya no deberían quedarse clavados.** El juego no mueve las copias que están lejos de ti, y antes se rehacían sin arreglarlo. Ahora se llevan por su recorrido hasta que se mueven solas o te acercas.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 53 de 53, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con 10 % de pérdida, 100 ms de retardo y coches lejanos sin física |
| Viajar de pasajero con el registro encendido (v2.5.25) | Validado en partida con un bot |
| Cambios de esta versión en partida | Pendiente |
