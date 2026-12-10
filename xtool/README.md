# Compilar Tharix con xtool (sin Mac)

Compila la app e instala en un iPhone desde Windows (WSL) o Linux. Es un camino alterno: la compilación oficial sigue siendo el proyecto de Xcode y el CI de macOS.

## Alcance de esta versión

Incluye la app completa (control BLE de la moto). **No incluye** el widget ni el Centro de Control: requieren App Group, que una cuenta gratuita de Apple no permite. Con cuenta gratuita la app instalada caduca a los 7 días.

## Requisitos (una sola vez)

Guía oficial: https://swiftpackageindex.com/xtool-org/xtool/documentation/xtool/installation-linux

1. **WSL2 con Ubuntu** (en PowerShell como administrador): `wsl --install -d Ubuntu`
2. **Toolchain Swift 6.4** para Linux (https://swift.org/install/linux).
3. **usbmuxd**: `sudo apt-get install usbmuxd libimobiledevice-utils`
4. **xtool** (AppImage de la última release en https://github.com/xtool-org/xtool/releases/latest), copiado a `/usr/local/bin/xtool`.
5. **Xcode.xip** (Xcode 27.1) descargado desde https://developer.apple.com/download/all/ con tu Apple ID.
6. **iPhone en WSL, vía el servicio de Apple de Windows** (no uses `usbipd`: la conexión se degrada y la instalación se cuelga o da `muxError`):
   1. Instala **Apple Devices** desde Microsoft Store y ábrela una vez (crea el servicio en el puerto 27015).
   2. Como administrador, ejecuta `powershell -ExecutionPolicy Bypass -File xtoolelay-windows.ps1`.
   3. En Ubuntu: `export USBMUXD_SOCKET_ADDRESS=<IP que imprime el script>:27015` (conviene añadirlo a `~/.bashrc`; no hace falta `usbmuxd` en Ubuntu).
7. `xtool auth` (sesión de Apple: clave de API si tienes cuenta de pago; contraseña + 2FA si es gratuita) y `xtool sdk install <ruta al Xcode.xip>`.

## Uso

Trabaja desde una copia del repo en el disco de Linux (`~/`), no desde `/mnt/d`, porque es mucho más rápido.

```bash
bash xtool/preparar.sh      # copia fuentes e imágenes (repetir tras cada cambio en backend/ o frontend/)
cd xtool
xtool dev                   # compila, firma e instala en el iPhone conectado
```

En el iPhone:

1. Conecta el cable, desbloquea y toca «Confiar».
2. El *Modo desarrollador* (Ajustes → Privacidad y seguridad) **no aparece hasta la primera instalación**; instala, actívalo y confirma el reinicio.
3. Ajustes → General → VPN y gestión de dispositivos → confía en tu Apple ID.

Notas: si Ubuntu ve el iPhone pero xtool falla con `muxError`, comprueba que `USBMUXD_SOCKET_ADDRESS` está definida y que el iPhone **no** está asignado a `usbipd` (`usbipd unbind --busid …`).

## Cómo está armado

- `Package.swift` y `xtool.yml`: paquete propio de xtool (el de la raíz solo ejecuta las pruebas).
- `Support/Tharix-Info.plist`: permisos y modos en segundo plano.
- `preparar.sh`: copia `backend/`, `frontend/Tharix/` y `frontend/Shared/` a `Sources/` y las imágenes a `Resources/` (ambas carpetas se generan y no se versionan).
- El bundle ID es `com.tharix.controller.xtool`, distinto del oficial, para evitar choques con el equipo que tenga registrado `com.tharix.controller`.
