# Los ports que ya tienes

In English: [INSTALLED_PORTS.md](INSTALLED_PORTS.md)

Si ya tienes un port en el PC, Scarlett lo usa donde está. No se copia nada, y sus shaders y partidas son los que ya tenías.

## Cómo los encuentra

Al abrirse, Scarlett mira en:

- La lista de programas instalados de Windows.
- Los ajustes de otros launchers de ports, que dicen dónde están el port, sus shaders y sus partidas.
- Las carpetas habituales de `%LOCALAPPDATA%` y `%APPDATA%`, el Escritorio, Descargas, la carpeta del juego y la que la contiene.

Lo que encuentra está en **Ports > Importar**. Si el tuyo está en otro sitio, escribe ahí su carpeta y pulsa **Usarlo donde está**.

Para apagar la búsqueda, desmarca "Buscar al abrir Scarlett los ports que ya están en este PC" en esa misma página.

## Qué hace con ellos

- Pone `ScarlettNet.asi` y los archivos de la sesión en la carpeta de mods de ese port. Ahí van también los mods que instales desde Scarlett.
- Abre el port con las mismas carpetas de shaders, partidas y mods que usaba antes.
- No lo actualiza, repara ni borra. Para eso, usa el launcher con el que vino.
- Lo que juegas en servidores se guarda aparte, en la carpeta de Scarlett.

**Dejar de usar este** deja su carpeta como está, y Scarlett no vuelve a cogerlo por su cuenta.

## Cuáles conoce

| Port | Qué conviene saber |
|---|---|
| Todos los de la lista **Ports** | Como si lo hubiera instalado Scarlett, salvo las actualizaciones |
| MiniXS | Se abre con `play` |
| Jaxe | Se abre con su propio programa |
| ReVIctory | Solo carga mods si se le pide al abrirlo, y Scarlett se lo pide |
| Victory, OceanDrive, FoxHound, kilo-nvidia | Mods en `%LOCALAPPDATA%\victory\mods`, no junto al programa |
| Otro derivado de Larp | Si su programa dice que abre el juego |

Ninguna de las cuatro filas que van de MiniXS a Victory se ha probado todavía con Scarlett.

Algunos programas no dicen nada de cargar mods. Scarlett te avisa, porque sin mods el juego se abre pero no entra en el servidor.

## Linux, con Proton

**Nadie de Scarlett lo ha probado.** Así debería funcionar, y puede fallar. Jugadores de otro proyecto cuentan que VODKA carga sus mods con Proton sin opciones extra.

1. Añade `ScarlettLauncher.exe` a Steam como juego que no es de Steam y elige un Proton reciente en sus opciones de compatibilidad.
2. Scarlett y el port tienen que estar en el mismo prefijo de Proton, porque comparten `%LOCALAPPDATA%`. Lo más sencillo es instalar el port desde Scarlett.
3. Si ya tienes el port en una carpeta, escríbela en **Ports > Importar**. Las carpetas de Linux se ven desde el disco `Z:`, por ejemplo `Z:\home\tu-usuario\vodka`.
4. Si la ventana de Scarlett sale en negro, añade `--software-render` a sus parámetros de lanzamiento.

Lo que más fácil es que falle son las páginas que los servidores ponen en pantalla: necesitan Microsoft WebView2 dentro del prefijo. Si lo pruebas, cuéntanos cómo fue en una [incidencia](https://github.com/JAlquezar/ScarlettLauncher/issues), con tu distribución, tu versión de Proton y tu port.
