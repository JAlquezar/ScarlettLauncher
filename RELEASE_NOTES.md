# Scarlett Launcher v2.5.33

Incluye ScarlettNet v2.35.2. Es la v2.5.32 con un texto corregido: en español, el juego decía que el plugin era el de la versión anterior.

Todo lo que sigue llegó con la v2.5.32, una revisión general antes de la siguiente partida, sin sistemas nuevos. Usa la misma versión en todos los PCs, con el servidor v2.5.28.

## Corregido en el juego

- **El cuerpo de un jugador caído** desaparecía a los 12 segundos y volvía a caer, una y otra vez. Ahora se queda hasta que se levanta o se va.
- **Un coche podía desaparecer mientras te subías a él**, si en ese momento dejaba de ser de este PC.
- **Golpes y disparos a un coche de otro** que se perdían si llegaban a la vez que las noticias de su dueño.
- **Al salir de un servidor** los otros jugadores y sus coches se quedaban en el mundo, y con el chat o la tienda abiertos podías quedarte sin controles.
- **Cargas largas:** se podían perder avisos de quién aparece o se va.
- **Tras un corte de más de medio minuto** una copia podía quedarse quieta hasta un minuto más.
- **Peatones** que habían bajado de un coche y cambiaban de PC se quedaban parados.
- El reloj parado por el servidor ahora vuelve a andar.

## Corregido en el launcher

- **El plugin se actualiza también al pulsar Jugar.** Antes solo al unirte a un servidor: con el juego ya abierto te quedabas con el anterior, sin un aviso claro. Ahora lo dice y no te mete con una versión distinta.
- **El registro completo se guarda en disco.** Antes se borraba cada vez que arrancaba el juego, y en partidas largas se perdía el principio.
- **Restaurar tu identidad** desde una copia creaba una identidad nueva. Ahora recupera la tuya, también si la restauraste con una versión anterior y el archivo sigue ahí.
- **Los ajustes** se guardan sin poder quedar a medias, con una copia del último bueno.
- Leer las normas o escribir la contraseña ya no agota el tiempo para conectar.

## Rendimiento

- Sin mando conectado, el plugin lo buscaba 30 veces por segundo. Ahora, cada 3 segundos.
- El launcher repinta su registro por grupos de líneas y solo si se está viendo.
- El diagnóstico de tirones cuenta ahora todo el tiempo del plugin, no solo las partes principales.

## English

The same as v2.5.32 with one text fixed, and everything from its general review. Use the same version on every PC, with server v2.5.28. Tested with simulated clients, not yet in a real session.

- Fixed: in Spanish, the game showed the previous version of the plugin.
- Fixed: the body of a downed player disappeared and fell again every few seconds.
- Fixed: a car could disappear while you were getting into it.
- Fixed: leaving a server could leave other players in the world, or you without controls.
- Fixed: the plugin is also updated when you press Play, not only when you join a server.
- Fixed: restoring your identity from a backup created a new one.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 57 de 57, y las comprobaciones nativas |
| Cliente real y servidor real, sin el juego | Sí, con clientes simulados, pérdida y retardo |
| Estos cambios en partida | Pendiente |
