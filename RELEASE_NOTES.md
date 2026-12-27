# Scarlett Launcher v2.6.2

Incluye ScarlettNet v2.39.0. Arreglos tras la quinta partida entre dos (27 de diciembre). Usa la misma versión en todos los PCs, con el servidor v2.6.2.

## Arreglado

- **Focos del coche que conduces:** el otro jugador ya los ve encenderse y apagarse. Llegaban bien, pero el juego del otro los volvía a cambiar según la hora del día.
- **Pantalla en negro o gris con algunos recursos:** una página de aspecto oscuro tapaba el juego entero.
- **Saltar en el sitio:** la copia prueba tres formas de saltar, las compara con el salto de su jugador y se queda con la que más se le parece.
- **Arrancar a correr:** la copia usa siempre la forma que mejor salió en la última partida.

## Mejor

- **Autopista:** los coches se piden antes y se crean hasta cinco a la vez cuando vas rápido, para que no aparezcan tan cerca.
- **Más actualizaciones por segundo:** a pie, 40 en vez de 20. Con pocos fotogramas se reparten bien: a 21 FPS salían 10 por segundo y ahora salen 20.
- **El ritmo lo decide el servidor** con `/synchz`, y el registro guarda cuál había en cada momento para poder comparar.

## Nuevo

- **Mantener F** (o el botón de subir del mando) junto al coche de otro jugador lo saca y te pone al volante. Pulsarla una vez sigue siendo subir de pasajero. A quien se lo quitan le sale un aviso.

## English

Use the same version on every PC, with server v2.6.2. Tested without the game: with the real server and an invented world.

- Fixed: other players now see the headlights of the car you drive turn on and off.
- Fixed: the screen turned black or grey with some resources.
- New: hold the key to get in beside another player's car to pull them out and take it. A short press still gets you in as a passenger.
- Better: at highway speed cars are asked for earlier and created up to five at a time.
- Better: twice as many updates per second on foot, spread evenly even at low FPS. The server can change the rate live.
- Better: jumping on the spot and starting to run look closer to the original.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 63 de 63, y las 12 comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, 12 ensayos con pérdida y retraso |
| Validado en partida | Pendiente |
