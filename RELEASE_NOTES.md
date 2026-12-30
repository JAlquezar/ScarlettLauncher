# Scarlett Launcher v2.8.0

Las páginas de los recursos se ven en la pantalla del móvil del juego. Incluye ScarlettNet v2.43.0. Úsalo con Scarlett Server v2.13.0.

## Nuevo

- **Una página dentro del móvil.** Cuando tocas un icono de un recurso, su página ocupa la pantalla del móvil que lleva el personaje. No se dibuja en ningún otro sitio.
- **El ratón se queda en esa pantalla**, con un punto como cursor. Al cerrar la página, o con Mayús+Escape, vuelve a ser del juego.
- **El registro cuenta qué pantalla usa el móvil** y cómo se veía antes de la página, para saber qué pasa si algo sale torcido.

Si la pantalla del móvil no aparece, la página se abre en la esquina, como en la v2.7.0.

## Si algo falla

| Para | Haz |
|---|---|
| Que las páginas se abran en la esquina | `setr scarlett_phone icons` en la consola del servidor |
| Dejar el móvil del juego como el original | `setr scarlett_phone off` en la consola del servidor |
| Contarnos qué pasó | Exporta el ZIP: las líneas empiezan por `[phone]` |

Si el juego se cierra dos veces seguidas con el móvil en la mano, esta versión deja de poner páginas en él. Los iconos siguen.

## English

- The pages of the resources are seen in the screen of the phone of the game.
- The mouse stays in that screen, with a dot as its cursor, until the page closes.
- If the screen of the phone is not found, the page opens on the corner, as before.
- It has not been checked in a game yet: `setr scarlett_phone icons` in the console of the server brings the corner back.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 71 de 71, y las comprobaciones nativas |
| Copiar la página a una textura como la del móvil | Sí, con Direct3D 12 real, fuera del juego |
| Validado en partida | Pendiente |
