# Dos juegos en un solo PC

In English: [TWO_GAMES.md](TWO_GAMES.md)

Para ver cómo te ve otro jugador sin otra persona ni otro PC, Scarlett puede abrir un segundo juego. Entra en tu servidor como si fuera alguien distinto, con su nombre, su clave y su personaje.

## Qué hace falta

| | |
|---|---|
| Memoria | Unos 18 GB más para el segundo juego, contando el archivo de paginación. Con 32 GB de RAM basta el que pone Windows. Con 16 GB, ponlo de 40 GB o más y cierra todo lo demás |
| Disco | Una copia del port, de unos cientos de megas. Los shaders son los mismos para los dos juegos y no se copian |
| Port | Cualquiera que cargue los mods de su propia carpeta. Victory y su familia los leen de una carpeta fija, así que no pueden |

El archivo de paginación está en **Configuración > Sistema > Acerca de > Configuración avanzada del sistema > Rendimiento > Opciones avanzadas > Memoria virtual**.

## Cómo se hace

1. Arranca tu servidor y entra con tu juego como siempre.
2. En el launcher, en **Ajustes > Hardware, Partidas y Menú**, pulsa **Abrir un segundo juego**. Te dice cuánta memoria hay libre.
3. Se abre un segundo Scarlett. La primera vez copia el port, y lo dice abajo. Espera a que diga que está listo.
4. Elige ahí tu servidor y pulsa **Conectar y Jugar**. El juego se abre en una ventana pequeña.

El segundo Scarlett es un launcher como el otro, con sus propios ajustes. Usa siempre el juego y el port del primero, y vuelve a copiar el port cuando lo actualizas.

## Qué conviene saber

- Cada juego solo oye el teclado cuando su ventana está delante. El mando lo oye el port, y puede que se muevan los dos juegos a la vez: usa el teclado.
- El micrófono es el mismo para los dos. Apaga la voz en uno, o te oirás a ti mismo.
- Cierra el segundo juego y el segundo Scarlett antes de actualizar el launcher o el port.
- Los mods que pusiste a mano no se copian. Los que pide el servidor se descargan como para cualquiera.

## Si algo va mal

| Qué ves | Qué hacer |
|---|---|
| Se cierra un juego, o Windows avisa de poca memoria | No caben los dos: cierra otros programas o agranda el archivo de paginación |
| El segundo juego tarda minutos al empezar | Está preparando shaders. En el segundo Scarlett, en **Ajustes > General y Pantalla**, deja encendido **Lazy Pipelines** |
| Al entrar el segundo, el primero sale del servidor | Los dos tienen la misma clave. Cierra el segundo Scarlett, borra `%LOCALAPPDATA%\ScarlettLauncher\profiles\second\identity_ed25519.json` y vuelve a abrirlo |
| Quieres empezar de cero | Ciérralo y borra `%LOCALAPPDATA%\ScarlettLauncher\profiles\second`. Ahí no hay nada del primer jugador |

Otros lo han probado con el port VODKA. Con Scarlett todavía no se ha probado en el juego.
