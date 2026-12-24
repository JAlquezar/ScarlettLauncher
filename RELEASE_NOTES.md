# Scarlett Launcher v2.5.30

Incluye ScarlettNet v2.34.0. Para la sincronización total, todos los jugadores necesitan esta versión y el servidor la v2.5.26.

## Nuevo

Todo dentro de `/fullsync on`, que se enciende en el servidor y sigue apagado por defecto.

- **Abolladuras.** El coche de otro jugador tiene los mismos golpes en la chapa que ve él, y le faltan las mismas piezas. Si lo repara, se repara.
- **Choques.** El coche aparcado contra el que chocas cede como uno de verdad. Antes, si lo llevaba otro PC, era un muro hasta que se enteraba. Uno del tráfico pasa a tu juego en cuanto lo golpeas.
- **Objetos empujados.** Contenedores, conos y cajas se mueven para todos y acaban en el mismo sitio.
- **De pie sobre un vehículo.** La copia va con él, y puede apuntar y disparar.
- **Golpes.** Se ven también al aire.
- **Aspecto.** Mojado, con sangre, ardiendo, con la linterna del arma encendida y dentro de los edificios. También la alarma de los coches.
- **Diagnóstico de red.** El log del plugin escribe el ping cada 30 segundos y cada corte, y dice si se paró el programa o la red.

## Corregido

- **Destruir el coche de otro con varios golpes** lo hace explotar para todos. Las notas de la v2.5.29 decían que ya funcionaba, y solo era así cuando se destruía de una vez.
- **Daño repetido.** Un coche que cambiaba de dueño podía mandar otra vez, como golpes nuevos, el daño que ya tenía. Y un solo golpe contaba como si siguieras golpeando.
- **Golpes pequeños** al coche de otro: antes no llegaban y ahora se suman. También las ventanillas que rompes.
- **Copias que andaban contra una pared** o que se daban la vuelta en un corte de red.
- **Ropa:** lo que se quita un jugador desaparece de su copia, y no se pierde la variante de una pieza.
- **Dos personas al mismo volante.** Con pérdidas de red, quien llegaba segundo podía quedarse sentado al volante de un coche que no le obedecía. Ahora pasa a otro asiento.
- **Entrar:** si una entrada falla, se cierra bien antes de la siguiente.

## English

Everything new is part of the full synchronization, which the server turns on and is off by default. Every player needs this version, and the server needs v2.5.26. Tested with simulated clients, not yet in a real session.

- Dents and lost parts of a car are the same for everybody.
- Parked cars give way when you crash into them, even if another PC simulates them.
- Pushed bins, cones and boxes end up in the same place for everybody.
- Players standing on a vehicle go with it, and can aim and shoot.
- Punches in the air, wet clothes, blood, fire, weapon torches and interiors are shared.
- Fixed: destroying another player's car with several hits now blows it up for everybody.
- Fixed: two players could end up at the same wheel on a bad connection.
- The plugin log now shows ping and every network cut.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 54 de 54, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con clientes simulados, pérdida y retardo |
| Estos cambios en partida | Pendiente |

Las granadas y demás objetos lanzados se comparten desde la v2.5.28. Tampoco se han visto aún en partida.
