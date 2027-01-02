# Privacidad: qué envía Scarlett, a quién y cómo se apaga

In English: [PRIVACY.md](PRIVACY.md)

Esta página es para quien juega con Scarlett Launcher. Quien monta un servidor tiene además [la del servidor](https://github.com/JAlquezar/ScarlettServer/blob/main/docs/PRIVACIDAD.md).

En resumen: no hay cuentas, ni anuncios, ni estadísticas de uso. El launcher descarga listas y actualizaciones, y da tu nombre y tu identidad al servidor en el que entras. Cualquier sitio al que se conecta ve tu dirección IP, como pasa con cualquier página web.

## Al abrir el launcher

| Dónde | Para qué | Qué envía | Cómo se apaga |
|---|---|---|---|
| `github.com` y sus direcciones (`api.github.com`, `raw.githubusercontent.com`) | Versiones nuevas del launcher, listas de ports y mods, versiones nuevas de los ports que tienes | El nombre y la versión del launcher | Las del launcher: **Ajustes**, "Comprobar actualizaciones del launcher al iniciar". Lo demás no tiene interruptor |
| `scarlett-api.jalquezar.com`, el hub de Scarlett | Lista de servidores públicos (otra vez cada minuto mientras miras esa página), listas de ports y mods, avisos y el `ScarlettNet.asi` actual | El nombre y la versión del launcher. Ni tu nombre ni tu identidad | No tiene interruptor. Con otra dirección en "Dirección de la lista de servidores", usa ese hub |
| Cada servidor de tu lista | Enseñar cuántos jugadores hay, a qué distancia está y si puedes entrar. Pregunta en su puerto web y en el puerto del juego | Nada más, pero quien lo lleva puede ver que tu dirección IP ha preguntado | **Ajustes**, "Preguntar a cada servidor de la lista a qué distancia está". Entonces solo se pregunta a los que añadiste tú, y a los demás cuando los miras |
| El hub de Scarlett, al entrar **con un código** | Que el servidor y tu PC se encuentren aunque ninguno tenga puertos abiertos | El código, tu dirección en Internet y las de tu casa, con un puerto. El hub se las da a ese servidor y las olvida: las de tu casa, solo si el servidor está en ella | No se envía nada si entras con la dirección |
| `stun.cloudflare.com` y `stun.l.google.com`, al entrar **con un código** | Saber con qué dirección te ve Internet | Una pregunta sin datos. Ven la dirección de la que sale, como cualquier página que visitas | No se les pregunta si entras con la dirección |
| `portwatch-vi.xyz` | Clasificación de los ports, otra vez cada minuto mientras miras esa página | El nombre y la versión del launcher | No tiene interruptor |

Algunos ports se publican en otros sitios (`victorybogdy.xyz`, `radicle.network` o el que añadas tú). El launcher pregunta allí cuando busca sus versiones.

## Al entrar en un servidor

El servidor recibe, y su dueño puede guardar:

- Tu nombre, color, descripción y personaje, tal como los escribiste en tu perfil.
- Tu identificador de jugador y tu clave pública. Se crearon al azar en tu PC y dicen que eres la misma persona que la última vez. La clave privada no sale de tu PC.
- La lista de mods que tienes instalados en ese port y, si el servidor tiene contraseña, la contraseña.
- Tu dirección IP.
- Mientras juegas: lo que hace tu personaje, lo que escribes en el chat y, mientras hablas, tu voz. El servidor pasa la voz a los demás y no la graba.

Cada servidor lo lleva su dueño, con sus normas, y puede añadir programas propios ("recursos"). Esos programas conocen tu nombre, tu identidad y tu dirección IP. Sus páginas también pueden conectarse a otros sitios de internet, que entonces ven tu dirección IP. No pueden llegar a los aparatos de tu casa ni a tu propio PC mientras esté marcado "Las páginas de un servidor no ven tu red de casa", que es como viene.

Para tener una identidad nueva, cierra el launcher y saca los archivos `identity_ed25519.json` y `config.json` de `%LOCALAPPDATA%\ScarlettLauncher`. Van juntos, y el segundo lleva también tus ajustes. Los servidores te tomarán por otra persona, y lo que tenías en ellos se queda con la identidad vieja.

## Solo si tú lo pides

- **Componentes de un port** (DLSS, FSR, SDL y otros): de `github.com` y `api.nuget.org`.
- **WebView2**: de Microsoft (`go.microsoft.com`), si falta y dices que sí. Es parte de Windows, y su privacidad es la de Microsoft.
- **Discord**: con "Discord Rich Presence" encendido, el launcher dice al Discord de tu PC a qué estás jugando. Viene apagado.
- **Registros**: "Exportar Logs" crea un ZIP en tu PC, sin claves ni contraseñas. No se envía a ningún sitio: tú decides a quién dárselo. Sí lleva tu nombre y las direcciones de los servidores.

## Lo que se queda en tu PC

Tus ajustes, tu perfil, tus servidores favoritos y tu identidad están en `%LOCALAPPDATA%\ScarlettLauncher`. Las contraseñas de servidores que quisiste recordar están cifradas con tu usuario de Windows. Nadie más tiene una copia, así que si borras esa carpeta se pierden. Ahí pueden estar también los ports que instalaste y sus partidas guardadas.

Los ports y el juego son programas de otros, y esta página no habla por ellos.
