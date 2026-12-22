# Scarlett Launcher v2.5.22

Incluye ScarlettNet v2.29.0. Necesita servidores con Scarlett Server v2.5.15 o posterior; se recomienda la v2.5.17.

## Cambios

- **Vehículos y tráfico con un solo dueño, apagado por defecto.** Lo enciende el administrador del servidor. Los coches de otros jugadores se crean con reintentos, los ocupantes siguen a su coche y el daño lo aplica quien lo conduce. Mientras el servidor no lo encienda, los vehículos funcionan como en la v2.5.21.
- **Reanimar** solo se ofrece durante los segundos en que funciona. El aviso "Reanimaste a..." aparece cuando el otro jugador se ha levantado de verdad.
- **Registros por sesión:** los de cada partida se guardan por separado en `mods\logs` (las 10 últimas) y el ZIP de diagnóstico incluye las 5 más recientes.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 53 de 53, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con 10 % de pérdida y 100 ms de retardo |
| Cambios de esta versión en partida | Pendiente |
