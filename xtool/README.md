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
6. **iPhone en WSL**: `usbipd-win` (https://learn.microsoft.com/windows/wsl/connect-usb) o el relé desde iTunes descrito en la guía de xtool.
7. `xtool setup`: inicia sesión (clave de API si tienes cuenta de pago; contraseña si es gratuita) y apunta al `Xcode.xip`.

## Uso

Trabaja desde una copia del repo en el disco de Linux (`~/`), no desde `/mnt/d`, porque es mucho más rápido.

```bash
bash xtool/preparar.sh      # copia fuentes e imágenes (repetir tras cada cambio en backend/ o frontend/)
cd xtool
xtool dev                   # compila, firma e instala en el iPhone conectado
```

En el iPhone: Ajustes → General → VPN y gestión de dispositivos → confiar en tu Apple ID. Activa el *Modo desarrollador* en Ajustes → Privacidad y seguridad.

## Cómo está armado

- `Package.swift` y `xtool.yml`: paquete propio de xtool (el de la raíz solo ejecuta las pruebas).
- `Support/Tharix-Info.plist`: permisos y modos en segundo plano.
- `preparar.sh`: copia `backend/`, `frontend/Tharix/` y `frontend/Shared/` a `Sources/` y las imágenes a `Resources/` (ambas carpetas se generan y no se versionan).
- El bundle ID es `com.tharix.controller.xtool`, distinto del oficial, para evitar choques con el equipo que tenga registrado `com.tharix.controller`.
