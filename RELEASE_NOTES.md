# Scarlett Launcher v2.24.0

El juego ya no se para un instante cada cinco segundos, y los demás jugadores llevan bien el brazo con un arma en la mano. Trae ScarlettNet v2.58.0. Úsalo con Scarlett Server v2.32.0.

## Arreglado

- **Un parón cada cinco segundos.** Al copiar el clima del servidor, el plugin buscaba en la memoria del juego de una forma muy lenta: entre 50 y 290 milisegundos cada vez, según el PC. Ahora no se nota.
- **El hombro y el brazo de los demás con un arma sin apuntar.** Si el jugador tenía el hombro en su sitio, su copia dejaba el que ponía su propia animación, y el brazo quedaba metido en el cuerpo.
- **Partes del cuerpo que dejaban de copiarse** después de que ese jugador se cayera o muriera una vez.
- **Cierres del juego que no quedaban anotados**, cuando se quedaba sin pila y otro programa usaba la poca que había.

## Nuevo

- El registro dice si los brazos de las copias quedan como los tiene su jugador. Si algo del juego los mueve después, pone qué hueso y cuánto.

## English

- The game no longer stands still for a moment every five seconds. The plugin was searching the memory of the game in a very slow way to copy the weather of the server.
- The shoulder and arm of other players look right when they carry a weapon without aiming.
- Parts of a body no longer stop being copied after that player has fallen or died once.
- The log now says whether the arms of other players come out as they should.
- A kind of crash that could go unrecorded is now always in the crash log.
- Not played in GTA VI yet. Use it with Scarlett Server v2.32.0.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | 320 de 320, y las comprobaciones en un juego simulado |
| Validado en partida | Pendiente |
