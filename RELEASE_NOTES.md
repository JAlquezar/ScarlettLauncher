# Scarlett Launcher v2.15.0

La sección de ports es nueva: clasificación en vivo de PortWatch, los ports que hoy se usan y ajustes para cada uno. No cambia ScarlettNet (sigue en v2.49.0). Úsalo con Scarlett Server v2.20.0.

## Nuevo

- **Clasificación en vivo.** Los ports salen ordenados por la nota de PortWatch, con los FPS y la VRAM que miden otros jugadores con tu marca de tarjeta. Se actualiza cada minuto mientras miras la página.
- **17 ports revisados:** VODKA Continued, Suspect, Tequila, VIctory Bogdy, Darner, Larp More Better, Mandy, Coroq, Clancy, Yotikz, Palmline, Merlin, VCRR, DarlingLucia, ReVIve, WingVIn y PengVIn. Los demás que aparezcan en PortWatch también se pueden instalar, con un aviso de que nadie de Scarlett los ha mirado.
- **Ya no dependen de GitHub.** Se descargan de donde publica cada autor: GitHub, Forgejo, GitLab o Radicle. Si un sitio falla se usa su copia, y una descarga cortada sigue por donde iba.
- **Ajustes para cada port:** reescalado, generación de frames, Reflex, resolución, HDR, controles, límites de memoria, argumentos y variables. Solo salen los que admite la versión que tienes instalada, y se ve la orden exacta que se va a ejecutar.
- **Cada port arranca a su manera.** Los que traen su propio launcher se abren con él.

## Cambia

- Los ports que ya no existen (LarpCity, VODKA original, SixMoon, Larp Iceboerg y otros) desaparecen de la lista. **Si tienes uno instalado, sigue ahí y funciona igual.**
- Quien no tenga ninguno empieza con VODKA Continued.
- Las copias de versiones anteriores ocupan 2 GB como mucho por port. Las dos últimas se guardan siempre.

## A tener en cuenta

- **WingVIn** hay que descargarlo de su web y traerlo con Importar. **PengVIn** es solo para Linux.
- El online está probado en partida solo con el VODKA original. En los demás está preparado, y en los que abren su propio launcher puede no cargar. La ficha de cada port lo dice.
- Si un port nuevo te da problemas, vuelve al anterior con "Usar este port", o a una versión previa en Versiones.

## English

- The Ports page is new: a live PortWatch ranking, with the score, the FPS and the VRAM that players measure on your brand of card.
- 17 reviewed ports, among them VODKA Continued, Suspect, Darner, Mandy, Clancy and Coroq. They are downloaded from wherever each author publishes: GitHub, Forgejo, GitLab or Radicle.
- Settings for each port: upscaling, frame generation, Reflex, HDR, controls, memory limits, arguments and variables. You only see the ones your installed version takes.
- Ports that no longer exist left the list. If you have one installed, it keeps working.
- Downloads that are cut go on from where they were.
- Installing has been checked for 15 ports. Playing with the new ones, alone or online, has not been checked yet.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 144 de 144 |
| Instalación real, desde el sitio de cada autor | Sí, 15 de 15, en Windows 10 con RTX 4070 Ti. Sin ejecutarlos |
| Validado en partida | Pendiente |
