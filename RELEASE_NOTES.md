# Scarlett Launcher v2.23.0

Nuestras aplicaciones vuelven al móvil del juego con cualquier port, tu coche es tuyo también para la policía y los talleres, y conserva su tuneo. Trae ScarlettNet v2.57.0. Úsalo con Scarlett Server v2.28.0.

## Arreglado

- **El móvil, con Suspect.** Ese port pone funciones suyas delante de algunas del juego, y Scarlett las tomaba por desconocidas: salían las aplicaciones originales y no las nuestras. Ahora las reconoce, y con ellas vuelven también los objetos y los dibujos propios de los servidores.
- **Tu coche es tuyo.** El juego olvidaba de quién era un coche dado por el servidor al terminar de crearlo. Al montar lo tomaba por robado, avisaba a la policía y los talleres pedían registrarlo. Ahora se vigila mientras el coche existe.
- **El tuneo se ve.** La pintura y las piezas se ponen hasta que el coche las lleva de verdad.
- **El dinero del juego es el del servidor,** también con una partida avanzada: se cuenta todo lo que hay en la cartera y en el banco, no solo una parte.

## Si algo falla

`scarlett_net.log` dice si el juego olvidó de quién es un coche, cuántas piezas lleva y qué pasa con el móvil. `/fullsync papers off` en la consola del servidor apaga lo de la propiedad de los coches.

## English

- Our applications are in the phone of the game again when you play with Suspect, and the objects and drawings of the servers work with it too.
- A car that the server gives you is yours: the police is not called when you get in, and the workshops do not ask for its papers.
- The paint and the parts of your car are put on until it really has them.
- The money of the game is the one of the server, also with a finished story.
- Not played in GTA VI yet. Use it with Scarlett Server v2.28.0.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | 320 de 320, y las comprobaciones en un juego simulado |
| Validado en partida | Pendiente |
