# Scarlett Launcher v2.7.0

Los recursos del servidor pueden poner sus aplicaciones en el móvil del juego. Incluye ScarlettNet v2.42.0. Úsalo con Scarlett Server v2.11.1.

## Nuevo

- **Aplicaciones en el móvil del juego.** Un recurso añade su icono, con nombre y punto de aviso, y recibe un evento cuando lo tocas. También puede quitar o bloquear iconos del juego.
- **Con Scarlett Phone 1.1.0 no hay que programar nada:** el garaje, las carreras y los grupos aparecen solos. Si no caben, uno de los iconos es "Más" y los abre todos.
- **El registro del jugador cuenta lo que pasa con el móvil:** cuándo sale, qué iconos tiene, cuáles entraron y qué se contestó en el Laboratorio.

Un icono nuevo aparece la próxima vez que sacas el móvil. Todavía usa dibujos del juego, no propios.

## Si algo falla

| Para | Haz |
|---|---|
| Dejar el móvil del juego como estaba, para todos | `setr scarlett_phone off` en la consola del servidor |
| Que solo Scarlett Phone deje de poner iconos | `icons = false` en `game`, en su `config.lua` |
| Contarnos qué pasó | Exporta el ZIP: las líneas empiezan por `[phone]` |

## English

- Resources can put their own apps in the phone of the game: a name, a dot, and an event when you choose them.
- They can also take away or lock icons of the game.
- With Scarlett Phone 1.1.0 the garage, the races and the groups are there without writing code.
- A new icon appears the next time that you take the phone out. It uses drawings of the game for now.
- `setr scarlett_phone off` in the console of the server leaves the phone as it was.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 71 de 71, y las 16 comprobaciones nativas |
| El código del móvil, sobre un ejecutable inventado con las mismas entradas que el real | Sí |
| Validado en partida | Pendiente |
