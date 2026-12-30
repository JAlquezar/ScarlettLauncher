# Scarlett Launcher v2.6.6

Lleva una prueba: dibujar en la pantalla del móvil que el personaje tiene en la mano. Incluye ScarlettNet v2.41.0. Úsalo con Scarlett Server v2.11.1.

## Nuevo

- **El plugin puede poner una imagen en una textura del juego.** De momento solo lo usa el Laboratorio, con `/lab start phone`. Si no lo pides, no se toca nada de los gráficos.
- **Nueve funciones más del juego para los recursos:** sacar, mover y guardar su móvil, y crear pantallas en objetos. Comprobadas contra el ejecutable de la build 1.0.2.1.

El resto no cambia respecto a la v2.6.5.

## Si algo falla

| Para | Haz |
|---|---|
| Quitar el móvil y su imagen | `/lab stop` en el chat |
| El juego se cierra al probarlo | No repitas esa prueba y exporta el ZIP: dirá en cuál de los tres pasos fue |

## English

- Experiment: the plugin can put a picture on the screen of the phone that your character holds. Only the Lab uses it: `/lab start phone`.
- Nine more functions of the game for resources: its phone, and screens on objects.
- If nobody asks for a screen, nothing changes in how the game draws.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 71 de 71, y las 14 comprobaciones nativas |
| Imagen copiada en una textura de prueba, con Direct3D 12 real | Sí |
| Validado en partida | Pendiente |
