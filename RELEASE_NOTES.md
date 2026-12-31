# Scarlett Launcher v2.9.0

Las páginas de los recursos se manejan con el mando. Incluye ScarlettNet v2.44.0. Úsalo con Scarlett Server v2.14.0.

## Nuevo

| Con el mando | En una página |
|---|---|
| Palanca izquierda | Mueve el puntero |
| A | Hace clic. Si lo último que usaste fue la cruceta, pulsa lo que está marcado |
| Cruceta | Va de un botón a otro |
| Palanca derecha | Sube y baja la página |
| B | Vuelve atrás o cierra |
| View y Menu, un segundo | Quita el control a cualquier página |

- El teclado y el ratón siguen igual, y se puede cambiar de uno a otro en cualquier momento.
- Mientras una página tiene el control, el personaje no se mueve con el mando. Al cerrarla, el juego no oye los botones que seguían pulsados.

## Arreglado

- Se perdía la primera tecla si una página todavía estaba cargando cuando se abría.

## Límites

- Para escribir hace falta un teclado.
- Vale cualquier mando que Windows vea como uno de Xbox. Uno de PlayStation necesita Steam o DS4Windows.

## Si algo falla

El ratón y el teclado siguen funcionando siempre. Para dejar el móvil del juego como el original, `setr scarlett_phone off` en la consola del servidor.

## English

- The pages of the resources can be used with a controller: the left stick moves the pointer, A clicks and B goes back.
- The directional pad goes from one button to the next, and the right stick scrolls.
- View and Menu, held for a second, take the control back from any page.
- The first key is not lost any more when a page is still loading.
- It has not been checked in a game yet. The mouse and the keyboard work as before.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 71 de 71, y las comprobaciones nativas |
| El mando en páginas de verdad | Sí, con un mando simulado, fuera del juego |
| Validado en partida | Pendiente |
