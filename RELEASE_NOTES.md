# Scarlett Launcher v2.10.0

Los recursos de FiveM encuentran en el juego lo que esperan. Incluye ScarlettNet v2.45.0. Úsalo con Scarlett Server v2.15.0.

## Nuevo

- **Las funciones de GTA V que usan los recursos de rol:** controles por su número, textos, ayudas, avisos, fundidos a negro, marcas en el suelo y en el mundo, y vehículos por su nombre. Las dibuja Scarlett sobre el juego.
- **Los sitios de Los Santos.** Cuando un recurso te lleva lejos, esperas quieto a que cargue la calle y quedas en el suelo. Si allí no hay suelo o es el mar, vuelves a donde estabas y el chat te lo dice.
- **Lo que este juego no tiene** responde algo que deja seguir al recurso, y el registro dice qué era y por qué.

## Arreglado

- La primera entrada en un servidor con muchos recursos esperaba a cada archivo por separado. Ahora bajan varios a la vez por la misma conexión.
- Un recurso se cortaba por lento mientras el PC estaba ocupado cargando el juego.

## Si algo falla

El dueño del servidor lo apaga desde su consola, sin reiniciar:

| Para | Orden |
|---|---|
| Quitar una función, o todas las que hace Scarlett | `/natives off <función>` o `/natives off fivem` |
| Que un recurso pueda dejarte en el aire | `setr scarlett_landing off` |

## English

- Roleplay resources made for FiveM find what they expect: controls, texts, notices, fades, markers and vehicles by their name.
- When a resource takes you to a place of the map of GTA V, you wait until the street is loaded and you are left on the ground. If there is no ground, you go back.
- What does not exist in this game does not stop the resource any more, and the log says what it was.
- The first time that you enter a server with many resources is faster, and a busy computer does not stop a resource any more.
- It has not been checked in a game yet. The owner of the server can turn each part off.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 71 de 71, y las comprobaciones nativas |
| Validado en partida | Pendiente |
