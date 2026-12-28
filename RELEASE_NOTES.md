# Scarlett Launcher v2.6.5

Arregla el cierre del juego que terminó la última partida, y la causa de que cada jugador viera coches distintos. Incluye ScarlettNet v2.40.0. Úsalo con Scarlett Server v2.11.0.

## Arreglos

- **El juego ya no se cierra porque falle una de sus funciones.** Antes, un fallo así lo dejaba esperando y a los 30 segundos se cerraba. Ahora se anota, se devuelve el control y la partida sigue. Si la misma función falla dos veces, no se vuelve a usar en esa sesión.
- **Subir o bajar de un coche ya no le arranca la puerta en la pantalla del otro.** Era lo que provocaba el cierre.
- **El tráfico tiene que coincidir más entre pantallas.** El plugin se paraba en 72 aunque el servidor permitiera más. Ahora decide el servidor, y `/trafficlimit` funciona hasta 110. Si tu juego crea más de los que caben, se le piden menos.

## Mejoras

- El registro dice qué función del juego falló (`[fault]`) y cuál tardó más en cada tirón.

Las peleas y el salto no cambian.

## Si algo falla

| Para | Consola del servidor |
|---|---|
| Menos tráfico, más fotogramas | `/trafficlimit 64` |
| Menos datos por segundo | `/synchz low` |

## English

- Fixed: the game could close about 30 seconds after one of its own functions failed. Now the session goes on.
- Fixed: getting in or out of a car no longer tears its door off on the screen of the others.
- Traffic should match better between players: the limit of the server is the one that counts, up to 110 cars.
- The log now says which function of the game failed or took too long.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 71 de 71, y las 13 comprobaciones nativas |
| Validado en partida | Pendiente |
