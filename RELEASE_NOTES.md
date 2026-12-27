# Scarlett Launcher v2.6.3

Arreglos del actualizador. Incluye ScarlettNet v2.39.0, el mismo de la v2.6.2: la partida no cambia.

## Arreglado

- **Decía "Estás en la última versión" sin haber podido comprobarlo.** Ahora dice que no ha podido y el motivo.
- **Si GitHub agota las consultas de tu conexión**, 60 por hora para toda la casa, el launcher lo mira por otra vía.
- **La comprobación ya no se queda pensando:** termina a los 25 segundos como mucho.
- Si una actualización falla justo al copiar un archivo, ese archivo también se restaura.

## English

- Fixed: it said "you have the last version" when it had not been able to check. Now it says so, and why.
- Fixed: when GitHub limits the checks of your connection, the launcher finds the new version another way.
- Fixed: a check could go on forever. It now ends in 25 seconds at most.
- Fixed: if an update fails while copying a file, that file is restored too.

## Estado

| Comprobación | Resultado |
|---|---|
| Compilado | Sí |
| Tests automáticos | Sí, 70 de 70 |
| Validado en partida | No hace falta: la partida no cambia |
