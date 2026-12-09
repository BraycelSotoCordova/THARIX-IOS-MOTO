# Tharix iOS

App SwiftUI para iPhone con iOS 17 o posterior. El Centro de Control requiere iOS 18 o posterior. Abre `frontend/Tharix.xcodeproj` y elige el esquema compartido `Tharix`.

## Flujo de trabajo (ramas, PR y calidad)

```
feature/… fix/… chore/…  ──PR──▶  develop  ──PR──▶  main
                                              (hotfix/… ──PR──▶ main, solo urgencias)
```

- `main`: versión estable. Solo recibe PR desde `develop` (o `hotfix/…`).
- `develop`: integración. Recibe los PR de todas las ramas de función.
- Nunca se sube directo a `main` ni a `develop`: todo entra por PR.
- Cada PR se abre con la plantilla (`.github/pull_request_template.md`) y debe cumplir su **Definición de Hecho (DoD)**.
- Para fusionar, el PR necesita: el CI en verde (**Pruebas Swift y archivo iOS sin firma**, **Compilar firmware ESP32**, **Definición de Hecho (DoD)**) y **al menos 1 aprobación de la otra persona del equipo** (`.github/CODEOWNERS`).
- Las reglas se activan con `bash .github/proteger-ramas.sh`, que debe ejecutar un administrador del repositorio.

## Firmware del ESP32

`esp32IOS.ino` se compila con el core `esp32:esp32@2.0.17`, placa *ESP32 Dev Module* y esquema de particiones *Huge APP*. El CI lo compila en cada PR.

## Compilación en GitHub Actions

`esp32IOS` es la raíz local del repositorio `THARIX-IOS-MOTO`. GitHub encontrará el workflow en `.github/workflows/ios-build.yml` cuando el contenido de esta carpeta esté en la raíz del remoto.

El workflow **Compilar Tharix iOS** se ejecuta en los pushes y pull requests a `main`. También se puede lanzar desde **Actions → Compilar Tharix iOS → Run workflow** cuando el archivo esté en la rama predeterminada. Usa `macos-26` con Xcode 26.5, ejecuta las pruebas y crea un archivo Release para iPhone. Verifica que el archivo contenga tanto la aplicación como su extensión de widgets. Esta compilación usa `CODE_SIGNING_ALLOWED=NO` y genera un `.xcarchive` temporal. [Imagen del runner macOS](https://github.com/actions/runner-images/blob/main/images/macos/macos-26-arm64-Readme.md)

## Verificación local en un Mac

Selecciona Xcode como entorno de desarrollo y ejecuta estos comandos desde la raíz del repositorio.

```bash
xcodebuild -version
swift test
xcodebuild archive \
  -project frontend/Tharix.xcodeproj \
  -scheme Tharix \
  -configuration Release \
  -destination 'generic/platform=iOS' \
  -archivePath build/Tharix.xcarchive \
  CODE_SIGNING_ALLOWED=NO
```

## Datos necesarios para firmar el IPA

El equipo de Apple Developer debe disponer de un certificado de distribución con clave privada exportable en `.p12`, su contraseña y un perfil de aprovisionamiento por cada target distribuido.

| Target | Bundle ID |
| --- | --- |
| Tharix | `com.tharix.controller` |
| TharixWidgets | `com.tharix.controller.widgets` |

Los dos perfiles deben autorizar el App Group `group.com.tharix.controller` y el grupo de Keychain declarado en `frontend/Shared/Tharix.entitlements`. Para una instalación Ad Hoc, ambos perfiles deben incluir los iPhone registrados que recibirán el IPA. Para TestFlight se usan perfiles de distribución de App Store. [Distribución a dispositivos registrados](https://developer.apple.com/documentation/xcode/distributing-apps-to-your-development-devices)

Guarda el certificado, la contraseña y los perfiles como secretos de Actions cuando se active la firma. El archivo `.gitignore` excluye los formatos habituales de firma y los productos locales de compilación. [Firma de apps de Xcode en GitHub Actions](https://docs.github.com/en/actions/how-tos/deploy/deploy-to-third-party-platforms/sign-xcode-applications)
