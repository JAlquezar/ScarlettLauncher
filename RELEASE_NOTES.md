# Scarlett Launcher v2.5.25

Incluye ScarlettNet v2.29.3. Necesita servidores con Scarlett Server v2.5.15 o posterior. Para usar el registro de entidades se recomienda la v2.5.21.

## Con el registro de entidades encendido

- **De pasajero, el juego ya no debería iniciar un forcejeo por el volante.** El asiento del conductor queda reservado para quien conduce.
- **Menos coches duplicados.** Un coche que el juego entrega tarde se aprovecha o se retira; antes se quedaba en el mundo sin dueño. Y si te subes a un coche mientras se está sustituyendo, conservas ese.
- **Las copias recién creadas tienen tiempo para asentarse** y los golpes que solo ocurren en tu juego ya no las estropean. Se rehacían varias veces seguidas.

## En todos los casos

- Una petición de creación antigua ya no puede borrar un vehículo o un personaje más nuevo.
- Un modelo de vehículo que no existe en el juego ya no llena el registro de mensajes.

El registro de entidades sigue apagado por defecto en los servidores.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 53 de 53, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con 10 % de pérdida, 100 ms de retardo y creaciones tardías |
| Cambios de esta versión en partida | Pendiente |
