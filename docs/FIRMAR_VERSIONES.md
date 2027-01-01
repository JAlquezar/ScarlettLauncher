# Firmar las versiones

Launcher, Server y Backend se actualizan solos desde GitHub. Hoy comprueban que el archivo ha llegado entero, pero no
quién lo ha publicado. Con la firma, un programa instalado solo acepta versiones firmadas con tu clave.

## Qué es la clave

Son dos textos que se crean juntos:

- **Clave privada**: sirve para firmar. Solo la tienes tú. Quien la consiga puede publicar en tu nombre.
- **Clave pública**: sirve para comprobar la firma. Va dentro de los programas y puede verla todo el mundo.

Mientras `tools/signing/public-keys.txt` no tenga ninguna clave pública, todo funciona como siempre.

## Activar la firma

Hazlo en este orden. Los pasos 1 a 4 no cambian nada para los usuarios; el 5 sí.

### 1. Publicar la versión puente

Publica una versión normal de Launcher, Server y Backend que ya incluya esta función. Todavía no llevan la clave.

### 2. Crear la clave

Abre PowerShell en la carpeta de ScarlettLauncher y escribe, con la carpeta que prefieras:

```
dotnet run --project tools/signing -- new-key "D:\ClaveScarlett\clave-privada.txt"
```

La orden guarda la clave privada en ese archivo y enseña en pantalla la pública, que empieza por `scarlett-public:`.
Copia esa línea.

Si dice que la carpeta es un repositorio de Git, elige otra. Es a propósito: así la clave no se sube por error.

### 3. Guardar una copia

Copia `clave-privada.txt` en un USB y guárdalo. Si pierdes la clave, los programas instalados no aceptarán más
versiones y cada usuario tendrá que descargar la nueva a mano.

No la envíes por correo, Discord ni chat, tampoco a Claude.

### 4. Dar la clave privada a GitHub

Repite esto en los tres repositorios, ScarlettLauncher, ScarlettServer y ScarlettBackend:

1. Abre el repositorio en GitHub y entra en **Settings**.
2. En el menú de la izquierda: **Secrets and variables**, y dentro **Actions**.
3. Pulsa **New repository secret**.
4. En **Name** escribe `SCARLETT_SIGNING_KEY`.
5. En **Secret** pega todo el contenido de `clave-privada.txt`. Empieza por `scarlett-private:`.
6. Pulsa **Add secret**.

GitHub no vuelve a enseñar ese texto a nadie. Desde ese momento cada versión se publica con un archivo más,
`SIGNED.json`, que es la firma.

### 5. Exigir la firma

Abre `tools/signing/public-keys.txt` en cada uno de los tres repositorios y pega debajo, en una línea, la clave pública
del paso 2. Es la misma para los tres. Súbelo y publica una versión de cada uno.

Quien instale esa versión solo aceptará, a partir de la siguiente, las que lleven tu firma.

## Comprobar que funciona

- La página de la versión en GitHub tiene el archivo `SIGNED.json`.
- En la ejecución de **Release**, el paso **Sign the release** dice `good signature`.
- Con el paquete y `SIGNED.json` descargados, esta orden dice lo mismo:

```
dotnet run --project tools/signing -- check ScarlettLauncher v2.16.0 SIGNED.json ScarlettLauncher-v2.16.0-win-x64.zip
```

## Si algo va mal

- **El paso Sign the release se para en rojo.** El repositorio ya tiene la clave pública, pero falta el secreto o no es
  su pareja. Es mejor que pare: esa versión no la podría instalar nadie. Revisa el paso 4 y vuelve a lanzarlo.
- **Un programa dice que la versión no lleva la firma de Scarlett.** Se queda en la versión que tiene. Comprueba que
  `SIGNED.json` está en la página de esa versión.
- **Crees que alguien tiene tu clave privada.** Crea otra con el paso 2, en un archivo nuevo. Añade su clave pública debajo
  de la antigua y publica una versión todavía firmada con la antigua. Después cambia el secreto por la nueva, borra la línea
  antigua y publica otra.

## Lo que la firma no cubre

- Quien entre en tu cuenta de GitHub puede publicar una versión, y GitHub la firmaría con el secreto. Activa la
  verificación en dos pasos en tu cuenta y en la de quien tenga permiso para subir cambios.
- La primera instalación, la que hace una persona desde la web, no la comprueba ningún programa de Scarlett.
