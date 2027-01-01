# Scarlett Launcher v2.16.0

Si el juego se cierra solo, ahora sabes por qué. Y el launcher mira que todo esté en su sitio antes de jugar. Trae ScarlettNet v2.50.0. Úsalo con Scarlett Server v2.21.0.

## Nuevo

- **Explica los cierres.** Cuando el juego se cierra o se queda parado, el launcher te dice en una frase dónde ha sido, y lo guarda para que puedas enviarlo.
- **`/bug <lo que pasa>`** en el chat del juego guarda un informe con lo que ocurría en ese momento.
- **Comprueba antes de jugar:** que tu GTA VI sea la versión 1.0.2.1, que no haya copias viejas de ScarlettNet en otras carpetas y que esté WebView2. Si algo falta, ofrece arreglarlo. Nunca borra nada.
- **Las páginas de un servidor no ven tu red de casa.** El móvil, las tiendas y demás siguen igual.
- **Página de privacidad** con cada sitio al que se conecta Scarlett.

## Cambia

- **El clima que eliges es el que se ve**, también con los nombres de GTA V.
- **Trenes y animales son de cada juego.** Compartirlos no funcionaba bien.
- **Con mucho tráfico aparecen menos coches** cuando el juego está a punto de llenarse. Antes se cerraba.
- Se ha quitado la casilla de estadísticas anónimas: nunca se envió nada.

## Arreglado

- La pintura y las piezas que se ponen después a un coche llegan a los demás, con sus daños correctos.
- **Si revientas el coche de otro jugador, también explota en su partida.** Se quedaba entero, porque esperaba un nivel de daño que el juego nunca marca.
- Una espera entre dos partes del juego que podía dejarlo parado al dar órdenes a los personajes.

## Si algo falla

| Para | Haz |
|---|---|
| Que no apunte los cierres | `/crashlog off` en el chat del juego |
| Que vuelva a aparecer todo el tráfico | `/limits off` en el chat del juego |
| Que las órdenes a los personajes vayan como antes | `/taskorder off` en el chat del juego |
| Que no compruebe nada al jugar | Ajustes, quita "Comprobar antes de jugar que todo está en su sitio" |
| Que una página llegue a un equipo de tu casa | Ajustes, quita "Las páginas de un servidor no ven tu red de casa" |

## English

- When the game closes or freezes by itself, the launcher says where in one sentence and keeps a log that you can send. `/bug <text>` saves a report while you play.
- Before playing, it checks the version of GTA VI, old copies of ScarlettNet and WebView2, and offers to fix what is wrong.
- The weather that the server picks is the one that you see.
- Paint, parts and damage of the cars reach everybody, and blowing up the car of another player blows it up for them too.
- With heavy traffic fewer cars appear when the game is about to run out of room, instead of closing.
- None of this has been played in GTA VI yet.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 167 de 167, y las comprobaciones en un juego simulado |
| Validado en partida | Pendiente |
