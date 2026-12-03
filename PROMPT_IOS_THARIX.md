# Prompt Maestro para Construir **Tharix iOS** (Swift / SwiftUI + CoreBluetooth)

> **Cómo usar este archivo:** Copia todo el contenido a partir de la sección **"PROMPT PARA EL AGENTE DE IA"** (o pasa este archivo completo como contexto a tu IDE/agente favorito — Xcode, Cursor, Antigravity, Windsurf, Claude Code — abierto sobre la raíz de este repositorio).  
> Este documento contiene el análisis arquitectónico completo, la ruta recomendada del proyecto y la especificación técnica exacta para replicar la app Android de **Tharix** en **iOS** conectándose al firmware dual `Arduino_ESP32_Control/esp32IOS/esp32IOS.ino`.

---

## Análisis previo y mejor ruta recomendada

1. **Ubicación ideal del proyecto iOS en el repositorio:**
   * Crear el proyecto Xcode en:
     `esp32-tcp-server-demo-main/esp32-mobile-app/ios/`
   * Queda exactamente paralelo a la app Android existente (`esp32-tcp-server-demo-main/esp32-mobile-app/android/`), compartiendo los assets de `drawable-nodpi/` y manteniendo una estructura monorepo ordenada (`android/` + `ios/` + `Arduino_ESP32_Control/esp32IOS/esp32IOS.ino`).
2. **Stack óptimo:** **Swift 5.10+ / SwiftUI nativo**, **Deployment Target: iOS 17.0+** (con mejoras opcionales `#available(iOS 18.0, *)` para `ControlWidget` en el Centro de Control).
   * *¿Por qué nativo y no React Native/Flutter?* Esta app depende de latencia de milisegundos en gestos sostenidos (`ARRANCAR` / `ARRANCAR_SOLTAR`), `CoreBluetooth` con *State Restoration* en segundo plano, `CoreHaptics`, `Keychain`, `ActivityKit` (*Live Activities* / *Dynamic Island*) y `AppIntents` (*Botón de Acción / Atajos / Siri*).
3. **Diferencias obligatorias Android → iOS (ya resueltas a nivel de firmware en `esp32IOS.ino`):**
   * **Bluetooth Classic SPP → BLE GATT (`CoreBluetooth`):** iOS bloquea Classic SPP sin chip MFi. `esp32IOS.ino` expone un servidor BLE GATT paralelo al SPP de Android usando el mismo protocolo texto/JSON.
   * **MAC Address → `CBPeripheral.identifier` (UUID):** iOS oculta las MAC reales por privacidad; el escaneo debe filtrar por Service UUID (`4faf0001-5448-4152-4958-000000000001`) y guardar el `UUID` del periférico.
   * **Watchdog en segundo plano:** iOS suspende los `Timer` cuando el usuario guarda el iPhone bloqueado en el bolsillo. `esp32IOS.ino` **no** corta la moto por falta de `HEARTBEAT` en BLE mientras la conexión física BLE siga viva; en su lugar, supervisa el enlace BLE nativo y el ESP32 empuja actualizaciones de estado cada `5 s` por la característica `STATE`.
   * **Botones físicos de volumen (`AccessibilityService` / `MediaSession`):** Prohibido en iOS. Se reemplaza aplicando buenas prácticas de Apple con **`AppIntents`** (para **Botón de Acción** de iPhone 15 Pro+, **Tocar Atrás / Back Tap**, **Atajos** y **Siri**).
   * **Botón flotante (`SYSTEM_ALERT_WINDOW`):** No existe en iOS. Se reemplaza con **Live Activity + Dynamic Island interactiva** (visible sobre Waze/Maps y pantalla bloqueada) y **Control Center Widget** (iOS 18+).

---

# PROMPT PARA EL AGENTE DE IA

````markdown
Eres un ingeniero Senior de iOS (Swift, SwiftUI, CoreBluetooth, CoreHaptics, ActivityKit, AppIntents y seguridad Apple). Tu misión es crear desde cero la aplicación móvil nativa para iOS de **Tharix** (control inteligente de motocicleta vía ESP32), replicando con máxima fidelidad la funcionalidad, lógica de seguridad y estética visual de la app Android existente, adaptando únicamente lo que iOS restringe a las APIs oficiales recomendadas por Apple (sin hacks que causen rechazo en App Review).

---

## 1. CONTEXTO DEL REPOSITORIO Y UBICACIÓN DEL PROYECTO

Trabajas dentro de este repositorio. Antes de escribir código, inspecciona estas rutas de referencia para extraer assets, lógica exacta y constantes:

1. **Firmware objetivo (fuente de verdad del protocolo):**
   - `Arduino_ESP32_Control/esp32IOS/esp32IOS.ino`
2. **Guía visual oficial y diseño Android:**
   - `frontendskills.md`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/res/values/colors.xml`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/res/values/strings.xml`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/res/layout/activity_pairing.xml`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/res/layout/activity_main.xml`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/res/layout/activity_settings.xml`
3. **Lógica de negocio Android de referencia:**
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/java/com/example/esp32controller/PairingActivity.java`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/java/com/example/esp32controller/MainActivity.java`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/java/com/example/esp32controller/SettingsActivity.java`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/java/com/example/esp32controller/controller/MotoController.java`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/java/com/example/esp32controller/model/BluetoothMotoModel.java`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/java/com/example/esp32controller/TharixMotion.java`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/java/com/example/esp32controller/TharixSplash.java`
4. **Imágenes oficiales a copiar en `Assets.xcassets`:**
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/res/drawable-nodpi/moto_login.jpg`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/res/drawable-nodpi/moto_menu.jpg`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/res/drawable-nodpi/moto_configuraciones.jpg`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/res/drawable-nodpi/tharix_logo.png`
   - `esp32-tcp-server-demo-main/esp32-mobile-app/android/app/src/main/res/drawable-nodpi/app_icon.png`

### Ruta obligatoria del proyecto iOS
Crea el proyecto Xcode y todo el código fuente iOS dentro de:
`esp32-tcp-server-demo-main/esp32-mobile-app/ios/`
- Proyecto: `esp32-tcp-server-demo-main/esp32-mobile-app/ios/Tharix.xcodeproj`
- Targets:
  1. `Tharix` (App principal iOS 17.0+, Swift 5.10+, SwiftUI)
  2. `TharixWidgets` (Widget Extension para Live Activity + Dynamic Island + ControlWidget iOS 18+)
  3. `TharixTests` (Pruebas unitarias con XCTest / Swift Testing)
- App Group compartido entre `Tharix` y `TharixWidgets`: `group.com.tharix.controller`

*(Nota sobre el repositorio: ignora `WifiMotoModel.java`, `MotoModel.java`, `ESP32_HTTP_Server.ino` y `server.js`; son código heredado de plantilla. La app real usa exclusivamente Bluetooth.)*

---

## 2. PROTOCOLO BLE GATT (EXACTO A `esp32IOS.ino`)

La app Android usa Bluetooth Classic (SPP), que iOS no soporta sin chip MFi. Por ello, `Arduino_ESP32_Control/esp32IOS/esp32IOS.ino` implementa un servidor BLE GATT con los mismos comandos y respuestas JSON.

### UUIDs obligatorios (`BLEConstants.swift`)
- **Service UUID:** `4faf0001-5448-4152-4958-000000000001`
- **RX Characteristic (`Write` / `WriteWithoutResponse`, iOS → ESP32):** `4faf0002-5448-4152-4958-000000000001`
- **TX Characteristic (`Read` / `Notify` con CCCD `0x2902`, ESP32 → iOS respuestas):** `4faf0003-5448-4152-4958-000000000001`
- **STATE Characteristic (`Read` / `Notify` con CCCD `0x2902`, ESP32 → iOS estado vivo):** `4faf0004-5448-4152-4958-000000000001`

### Reglas de transporte BLE (`CoreBluetooth`)
1. **Escaneo:** Filtrar por `CBUUID(string: "4faf0001-5448-4152-4958-000000000001")`. Leer nombre visible de `advertisementData[CBAdvertisementDataLocalNameKey] ?? peripheral.name ?? "Moto Tharix"`. Permitir refresco manual (*pull-to-refresh* y botón *"Buscar motos cercanas"*).
2. **State Restoration & Background:**
   - Activar `UIBackgroundModes`: `bluetooth-central`.
   - Inicializar `CBCentralManager` con `CBCentralManagerOptionRestoreIdentifierKey: "com.tharix.central"` y `CBCentralManagerOptionShowPowerAlertKey: true`.
   - Implementar `centralManager(_:willRestoreState:)` para recuperar periféricos conectados si iOS despertó la app tras suspensión.
3. **Framing y MTU:**
   - Al conectar: descubrir el servicio `4faf0001-...`, descubrir las características `RX`, `TX` y `STATE`, y suscribirse (`setNotifyValue(true, ...)`) a **ambas** (`TX` y `STATE`) antes de enviar el primer comando.
   - Enviar comandos en UTF-8 terminados en `\n` por `RX` (usar `.withResponse` por defecto para fiabilidad y respetar `peripheral.maximumWriteValueLength(for: .withResponse)`). Para comandos urgentes de tiempo real como `ARRANCAR_SOLTAR`, asegurar entrega inmediata incluso si hay otro comando esperando en cola.
   - En `TX` y `STATE`, acumular bytes recibidos en un buffer UTF-8 hasta detectar `\n` (o cierre JSON `}` si llegara completo) para tolerar fragmentación en paquetes de 20 bytes si aún no se negoció un MTU mayor.
4. **Cola serial y Timeout:**
   - Ejecutar comandos en orden secuencial (un comando en vuelo a la vez, cola serializada) con **timeout de 4.0 segundos** (`TIMEOUT_MS = 4000`), excepto `ARRANCAR_SOLTAR` que debe tener prioridad de envío y no quedar bloqueado detrás de un `HEARTBEAT`/`STATUS`.

### Comandos y Respuestas JSON exactas del firmware
- `PIN:<6_chars>\n`
  - Éxito: `{"ok":true,"accion":"pin_ok"}`
  - Error PIN: `{"ok":false,"error":"pin_incorrecto","restantes":N}`
  - Bloqueo temporal: `{"ok":false,"error":"bloqueado","segundos":S}`
  - Otro teléfono conectado (Android en SPP): `{"ok":false,"error":"otra_app_activa"}`
- `CONECTAR\n`
  - Éxito: `{"ok":true,"accion":"conectar"}` *(nota: al conectar NO activa el contacto automáticamente)*
  - Llave física iTag activa: `{"ok":false,"error":"itag_activo"}`
- `STATUS\n`
  - Respuesta: `{"conectado":true|false,"contacto":true|false,"arrancando":true|false,"modo":"app"|"itag"}`
- `HEARTBEAT\n`
  - Respuesta: `{"ok":true,"accion":"heartbeat"}`
- `ENCENDER\n`
  - Respuesta: `{"ok":true,"accion":"encender"}`
- `ARRANCAR\n`
  - Éxito: `{"ok":true,"accion":"arrancar"}` *(activa contacto + relé de arranque continuamente hasta `ARRANCAR_SOLTAR`)*
  - Conflicto: `{"ok":false,"error":"arranque_en_progreso"}`
- `ARRANCAR_SOLTAR\n`
  - Respuesta: `{"ok":true,"accion":"arrancar_soltar"}`
- `APAGAR\n`
  - Respuesta: `{"ok":true,"accion":"apagar"}` *(corta contacto y arranque, mantiene sesión y conexión BLE activas)*
- `DESCONECTAR\n`
  - Respuesta: `{"ok":true,"accion":"desconectar"}` *(corta todo y cierra sesión)*
- Cualquier comando sin PIN previo:
  - Respuesta: `{"ok":false,"error":"no_autenticado"}`

*(Nota sobre `STATE` characteristic `4faf0004-...`: mientras iOS esté conectado y autenticado, el ESP32 empuja `{"conectado":...,"contacto":...,"arrancando":...,"modo":"app"}` en cada cambio de estado y cada 5 s como keepalive. Actualizar la UI y Live Activity con estas notificaciones sin interferir con el parser de comandos de `TX`.)*

---

## 3. LÓGICA DE NEGOCIO, SEGURIDAD Y RESILIENCIA (PARIDAD CON ANDROID)

Replica exactamente las máquinas de estado de `PairingActivity.java`, `MainActivity.java` y `MotoController.java`:

### A. Seguridad de PIN y Almacenamiento
1. **PIN de 6 caracteres alfanuméricos:** El firmware admite números y letras (ej. `999077` o alfanumérico configurado por modo programación).
2. **Almacenamiento seguro (Buenas prácticas iOS):**
   - Guardar el PIN **exclusivamente en Apple Keychain** (`Security.framework`, `kSecClassGenericPassword`, `kSecAttrAccessibleAfterFirstUnlock`, compartido en el Keychain Access Group si se usa desde `AppIntents`/`Widgets`), **NUNCA** en `UserDefaults`.
   - Guardar en `UserDefaults(suiteName: "group.com.tharix.controller")`:
     - `saved_peripheral_uuid` (String UUID del `CBPeripheral`)
     - `saved_name` (nombre visible de la moto)
     - `auto_reconnect` (Bool, default `true`)
     - `vibrate_on_start` (Bool, default `true`)
     - `pin_security_round` (Int)
     - `pin_security_fails` (Int)
     - `pin_lockout_until` (TimeInterval epoch ms o `Date`)
3. **Bloqueo progresivo anti-fuerza bruta:**
   - Si el firmware responde `"bloqueado"` con `"segundos"`, aplicar exactamente esa duración.
   - Llevar respaldo local sincronizado de rondas (igual que `PairingActivity.java`):
     - Ronda `0`: `4` intentos fallidos → bloqueo **20 s**
     - Ronda `1`: `3` intentos fallidos → bloqueo **40 s**
     - Ronda `2`: `1` intento fallido → bloqueo **3 min (180 s)**
     - Ronda `3+`: `1` intento fallido → bloqueo **1 hora (3600 s)**
   - Al acertar el PIN: resetear `round = 0`, `fails = 0`, eliminar `lockout_until`.
   - Al haber bloqueo activo: deshabilitar todos los controles de vinculación (opacidad `0.45`) y mostrar la tarjeta de advertencia roja con cuenta regresiva `MM:SS` en fuente tabular (`.monospacedDigit()`).

### B. Flujos de Conexión, Heartbeat y Microcortes
1. **Al abrir la app (`RootCoordinator` / `AppState`):**
   - Mostrar `TharixSplashView` con entrada suave (`240 ms`).
   - Verificar si `auto_reconnect == true`, existen `saved_peripheral_uuid` + `saved_pin` en Keychain y no hay bloqueo activo (`Date() >= lockoutUntil`):
     - Si es así, saltar directo a `CockpitView` e iniciar auto-conexión BLE (`retrievePeripherals(withIdentifiers:)` con fallback a escaneo corto por Service UUID si iOS aún no cacheó el periférico).
     - Si no, permanecer en `PairingView`.
2. **En `PairingView` al tocar "Vincular y Entrar" (o "OK" del numpad):**
   - Conectar al periférico seleccionado → habilitar notificaciones → enviar `PIN:<pin>` → si responde `pin_ok`: resetear contadores de seguridad, si "Recordar dispositivo" está marcado guardar UUID + nombre en `UserDefaults` y PIN en Keychain, enviar `DESCONECTAR` (para replicar la verificación limpia de Android o transicionar directamente reutilizando el canal limpio hacia `CockpitView`), y navegar a `CockpitView`.
   - Si falla PIN: vibración de error (`UINotificationFeedbackGenerator().notificationOccurred(.error)`), animación horizontal *shake* en las 6 celdas de PIN (`[-6, +5, -3, +2, 0] pt` en `260 ms`), limpiar las 6 celdas y actualizar intentos restantes o activar bloqueo.
3. **En `CockpitView` (conexión y operación):**
   - Secuencia de conexión: `connect` → `PIN:<pin>` → `CONECTAR` → `STATUS`.
   - En primer plano (`scenePhase == .active`): enviar `HEARTBEAT` cada **5.0 s** (`HEARTBEAT_INTERVAL = 5.0`).
   - En segundo plano (`scenePhase == .background`): pausar el `Timer` de `HEARTBEAT` de app (porque iOS suspende timers y `esp32IOS.ino` mantiene la sesión BLE viva por supervisión de enlace y push cada 5 s en `STATE`). Al volver a `.active`, ejecutar `STATUS` inmediatamente si sigue conectado, o reconectar si se desconectó.
   - **Tolerancia a microcortes (idéntico a `MotoController.java`):**
     - Si falla un comando, heartbeat o cae el enlace BLE inesperadamente mientras `systemActivated == true`:
       - Mostrar aviso no intrusivo: `"⚠️ Señal Bluetooth débil — reintentando (N)..."`.
       - Reintentar cada **2.0 s** (`connect` → `PIN` → `CONECTAR` → `STATUS`).
       - Solo disparar `autoShutdown` (estado `DISCONNECTED`, contacto/arranque en OFF, alerta modal `"⚠️ Moto apagada: Se perdió la señal y la ignición fue cortada automáticamente por seguridad."`) cuando se acumulen **≥ 3 fallos consecutivos** Y hayan pasado **≥ 17.0 s** desde el primer fallo.
   - **Errores específicos a manejar con claridad:**
     - `pin_incorrecto` / `bloqueado`: borrar `saved_pin` del Keychain, desconectar, mostrar alerta `"🔒 Autenticación Fallida"` que redirija a `PairingView`.
     - `itag_activo`: cancelar reconexión, mostrar `"Llave física iTag activa en la moto. Aléjala o apágala para controlar desde la app."`.
     - `otra_app_activa`: mostrar `"Otro teléfono (Android) está controlando la moto actualmente."`.

### C. Seguridad Crítica del Arranque Sostenido
- Al soltar el dedo, moverlo fuera del botón (> touch slop), cancelarse el gesto por llamada/notificación del sistema, pasar la app a `.inactive`/`.background`, o caer el socket BLE mientras `startRequested == true`:
  - **Detener háptica de arranque inmediatamente.**
  - **Enviar `ARRANCAR_SOLTAR\n` de inmediato.**
  - Restaurar escala del dial a `1.0`.

---

## 4. SISTEMA DE DISEÑO VISUAL EXACTO (DARK CYBER-AUTOMOTIVE / STEALTH NEON)

Implementa `TharixTheme.swift` replicando los colores, radios, velos, tipografía y micro-interacciones definidas en `frontendskills.md` y los drawables XML de Android:

### Paleta de Colores (`Color` extensions)
- `bgAbsolute`: `#050509`
- `bgMain`: `#0B0A14`
- `bgCard`: `#131122`
- `bgCardTranslucent`: `#131122` al **80%** de opacidad (`#CC131122`)
- `bgSheetTranslucent`: `#131122` al **90%** de opacidad (`#E6131122`)
- `bgElevated`: `#1E1B30`
- `strokeSubtle`: `#2D284A`
- `colorPrimary`: `#7C3AED`
- `colorPrimaryDark`: `#4C1D95`
- `violetGlow`: `#8B5CF6`
- `neonMagenta`: `#D946EF`
- `violetLight`: `#A78BFA`
- `textPrimary`: `#F5F3FF`
- `textSubtitle`: `#9CA3AF`
- `textMuted`: `#6B6685`
- `colorConnected`: `#22C55E`
- `colorWarning`: `#F59E0B`
- `colorDanger`: `#EF4444`
- `bgError`: `#1C0B12`
- Velos sobre imágenes de fondo:
  - Login/Pairing: `#05050D` al `35%` (`#5905050D`)
  - Cockpit: `#000000` al `25%` (`#40000000`)
  - Settings: `#05050D` al `30%` (`#4D05050D`)

### Micro-interacciones y Háptica (`TharixMotion` + `HapticsManager`)
- Todo botón interactivo comprime a escala `0.95` al presionar (`80 ms`, `easeOut`) y vuelve a `1.0` (`150 ms`, `easeOut`).
- El dial en modo arranque comprime a escala `0.91`.
- Transiciones rápidas (`150 ms – 240 ms`), sin rebotes exagerados.
- **CoreHaptics (`HapticsManager.swift`):**
  - Tap de tecla del PIN: `UIImpactFeedbackGenerator(style: .light)`.
  - Toggle Contacto ON/OFF: `UIImpactFeedbackGenerator(style: .medium)` (solo si `vibrate_on_start` está activo, o feedback táctil sutil).
  - Arranque sostenido (`ARRANCAR`): patrón continuo `CHHapticEngine` reproduciendo pulsos cortos repetitivos (`70 ms` activo / `30 ms` pausa, intensidad `0.85`, sharpness `0.6`) mientras el dedo esté presionado, cancelado al instante al soltar (respetando la preferencia `vibrate_on_start`, con fallback seguro si el dispositivo no soporta `CoreHaptics`).
  - Error PIN / Pull-to-refresh: `.error` / `.soft`.

---

## 5. ESPECIFICACIÓN DE PANTALLAS Y COMPONENTES UI

### 1. `TharixSplashView`
- Fondo radial desde `#4C1D95` (centro, radio ~192 pt) hacia `#050509` (bordes).
- Logo `tharix_logo` (o `app_icon` según asset) centrado a `104×104 pt`, animación de entrada `scale 0.92 → 1.0` y `opacity 0 → 1` en `240 ms` (`easeOut`).
- Debajo (`offset y: +92 pt`): texto discreto (`12 pt`, `#9CA3AF`) `"Preparando Bluetooth…"` o `"Conectando con tu moto…"` + barra indeterminada minimalista (`72×4 pt`) en `#8B5CF6`.

### 2. `PairingView` (Pantalla de Vinculación y PIN)
- **Fondo:** `moto_login` con `.scaledToFill()` y velo `#5905050D`, ignorando safe areas.
- **Scroll + Pull-to-Refresh (`.refreshable`):** Ejecuta escaneo BLE de motos cercanas.
- **Hero superior:** Altura responsiva (~36%–44% de pantalla, mínimo `144 pt`) con gradiente inferior (`#00050509` → `#D90B0A14` → `#F5050509`), botón circular de Ajustes (`42×42 pt`, borde `#2D284A`, fondo `#661E1B30`, icono `gearshape`) arriba a la derecha, logo `tharix_logo` (`56×52 pt`) y subtítulo `"Control inteligente para tu moto"` (`13 pt`, `#9CA3AF`).
- **Sheet / Panel inferior (`#E6131122`, top corners `28 pt`, borde `1 pt` `#2D284A`, ancho máx `520 pt`):**
  1. **Selector de Dispositivo Bluetooth (`52 pt` alto, radio `14 pt`, fondo `#1E1B30`, borde `1 pt` `#2D284A`):**
     - Muestra icono Bluetooth (`#A78BFA`), etiqueta `"Dispositivo Bluetooth"` (`11 pt`, `#A78BFA`), menú/picker desplegable `"— Seleccionar moto —"` con los dispositivos BLE detectados (mostrando nombre + señal RSSI opcional).
  2. **Cabecera `"PIN DE SEGURIDAD"`:**
     - Texto uppercase `11 pt` bold tracking `1.3` (`#A78BFA`).
     - Botón **mostrar/ocultar PIN** (`40×40 pt`, `eye` / `eye.slash`).
     - Botón **teclado nativo** (`40×40 pt`, `keyboard`) que abre el teclado del sistema (`.asciiCapable`, `autocorrectionDisabled`, para PINs con letras).
  3. **6 Celdas de PIN (`pinCell1` – `pinCell6`):**
     - Contenedor máx `304 pt`, separación `8 pt`, altura `52 pt`, radio `12 pt`, fondo `#1E1B30`.
     - Borde `1 pt`: `#8B5CF6` en la celda activa actual, `#2D284A` en el resto.
     - Texto `20 pt` bold `.monospacedDigit()`: `"●"` (oculto) o carácter real (visible) en `#F5F3FF`; `"–"` en `#6B6685` si vacío.
  4. **Teclado Numérico integrado (`3 × 4`):**
     - Visible por defecto; se oculta suavemente cuando el teclado nativo está abierto.
     - Filas: `1-2-3`, `4-5-6`, `7-8-9`, `DEL (delete.left) - 0 - OK`.
     - Teclas `0–9`: altura `48–56 pt`, radio `12–14 pt`, fondo `#1E1B30` al `80%`, texto `18 pt` bold `#F5F3FF`.
     - `DEL`: fondo `#131122` al `60%`.
     - `OK`: fondo `#7C3AED`, texto `"OK"` `#FFFFFF`.
  5. **Controles finales:**
     - Toggle/Checkbox `"Recordar dispositivo"` (altura mínima `44 pt`).
     - Botón primario `"Vincular y Entrar"` (`54 pt` alto, radio `16 pt`, fondo `#7C3AED`, texto `15 pt` bold `#FFFFFF`).
     - Botón texto `"Buscar motos cercanas"` (`44 pt` alto, `12 pt`, `#A78BFA`).
     - Mensaje de estado `pairingStatus` (`12 pt`, transición suave de opacidad).
     - Tarjeta de bloqueo `cardSecurityWarning` (`#1C0B12`, borde `1 pt` `#EF4444`, radio `16 pt`): `"PIN bloqueado temporalmente"`, `"Podrás intentarlo de nuevo en"`, y contador `MM:SS` (`24 pt` bold `.monospacedDigit()`).

### 3. `CockpitView` (Tablero Principal)
- **Fondo:** `moto_menu` con `.scaledToFill()` + velo `#40000000`.
- **Layout adaptativo para faros:** Usar `GeometryReader` para calcular un espaciador superior dinámico (replicando `reserveHeadlightSpace()` de `MainActivity.java` según relación `1376 / 768` del arte de fondo) de modo que la tarjeta de estado quede debajo de los faros violetas de la ilustración en cualquier tamaño de iPhone.
- **Header:** Botón circular de Ajustes (`48×48 pt`, fondo `#1E1B30`, borde `1 pt` `#2D284A`) alineado a la derecha.
- **Scroll + Pull-to-Refresh (`.refreshable`):** Consulta `STATUS` si está conectado (con háptica sutil y toast/banner `"Conexión actualizada"`), o intenta reconectar si está desconectado.
- **Tarjeta de Estado Bluetooth (`#CC131122`, radio `20 pt`, borde `1 pt` `#2D284A`, padding `12 pt`):**
  - Círculo `40×40 pt` con icono Bluetooth.
  - Punto semántico `8×8 pt` + texto estado bold `14 pt`: `"Conectado"` (`#22C55E`), `"Conectando…"` (`#F59E0B`), `"Desconectado"` (`#EF4444`).
  - Subtítulo con el nombre de la moto (`12 pt`, `#9CA3AF`).
  - Botón `"Reconectar"` (`#1E1B30`, radio `12 pt`, `12 pt` bold) visible solo cuando está `Desconectado`.
- **Dial Central Unificado (`260×260 pt` exterior / `164×164 pt` botón central):**
  - Anillo exterior circular (`260×260 pt`, fondo `#CC131122`, trazo `2 pt`):
    - Reposo (`Contacto OFF`): borde `#2D284A`.
    - Activo (`Contacto ON`): halo radial `#668B5CF6` → transparente + borde `2 pt` `#7C3AED`.
    - Arrancando: halo radial `#997C3AED` → `#55F59E0B` → transparente + borde `2 pt` `#F59E0B` con pulso de opacidad (`0.72 ↔ 1.0` cada `200 ms`).
  - Núcleo interactivo circular (`164×164 pt`, borde `1.5 pt` `#2D284A`, fondo `#1E1B30` en reposo o gradiente radial `#4C1D95` → `#1E1B30` cuando activo) con `tharix_logo` centrado (padding `28 pt`, opacidad `0.85` en reposo, `1.0` activo).
  - **Gesto dual preciso:**
    - Usar `DragGesture(minimumDistance: 0)` combinado con un timer de `375 ms` (`START_HOLD_MS`) y tolerancia de arrastre (~`12–16 pt`):
      - Al presionar (`onChanged` inicial): escala `0.95` y arranca timer de `375 ms`.
      - Si suelta antes de `375 ms` dentro del área: **Toque corto** → envía `ENCENDER` (si OFF) o `APAGAR` (si ON) + háptica de confirmación.
      - Si sigue presionado al cumplir `375 ms`: entra en **Arranque** → escala `0.91`, inicia `CoreHaptics` continuo, envía `ARRANCAR`.
      - En el instante en que suelta o cancela (`onEnded`, o si arrastra fuera del dial): si había entrado en arranque, envía `ARRANCAR_SOLTAR` y detiene háptica inmediatamente.
- **Etiquetas debajo del Dial:**
  - Estado (`14 pt` bold `.monospacedDigit()`): `"Contacto: OFF"` (`#9CA3AF`), `"Contacto: ON"` (`#A78BFA`), `"⚡ Arrancando motor…"` (`#F59E0B`).
  - Ayuda fija (1 línea, sin saltos de layout, `12 pt`, `#6B6685`): `"Toca para encender/apagar • Mantén presionado para arrancar"`.
- **Banner de error (`#1C0B12`, borde `1 pt` `#EF4444`, radio `16 pt`, `minHeight: 48 pt`):** Espacio reservado para evitar saltos bruscos de layout.

### 4. `SettingsView` (Configuración)
- **Fondo:** `moto_configuraciones` con `.scaledToFill()` + velo `#4D05050D`.
- **Header:** Botón circular Volver (`48×48 pt`), título `"Configuración"` (`22 pt` bold `#F5F3FF`), pequeño `tharix_logo` (`26×26 pt`).
- **Sección `CONEXIÓN` (tarjeta `#CC131122`, radio `20 pt`, borde `1 pt` `#2D284A`):**
  - *Auto-reconectar*: `"Conectar automáticamente al abrir la app"` (Switch tint `#7C3AED`).
  - *Olvidar dispositivo guardado*: muestra nombre guardado o `"Ninguno guardado"` + botón `"Olvidar"` (`#1C0B12`, borde `1 pt` `#EF4444`, texto `#EF4444`). Al pulsar: corta supervisión, envía `DESCONECTAR` si conectado, cierra BLE, borra Keychain (`saved_pin`) y `UserDefaults` (`saved_peripheral_uuid`, `saved_name`) y regresa limpiamente a `PairingView`.
- **Sección `SEGURIDAD Y COMPORTAMIENTO`:**
  - *Vibrar al arrancar*: `"Vibración háptica de confirmación al dar arranque"` (Switch).
  - *Accesos rápidos en iOS (reemplazo nativo a botones de volumen y botón flotante de Android)*:
    - Tarjeta/fila informativa interactiva para **Botón de Acción / Tocar Atrás / Siri (Atajos)** con `ShortcutsLink` o guía directa explicando cómo asignar `"Arrancar Moto"` y `"Encender/Apagar Contacto"` sin abrir la app.
    - Toggle *"Live Activity en Pantalla Bloqueada"* (`ActivityKit`, habilita/deshabilita mostrar los controles rápidos sobre el lockscreen y Dynamic Island mientras está conectado).
- **Sección `ACERCA DE`:** Versión `3.0.0`.
- **Footer:** Línea divisoria horizontal `1 pt` con gradiente violeta (`#007C3AED` → `#7C3AED` → `#007C3AED`) y texto `"By THARIX 2026 — Todos los derechos reservados"` (`10 pt`, `#6B6685`).

---

## 6. EXTENSIONES NATIVAS DE iOS (EQUIVALENTE A SERVICIOS ANDROID)

> **Regla arquitectónica de procesos en iOS:** La conexión BLE (`BLEMotoService`) vive exclusivamente en el **proceso principal de la app `Tharix`**. Los intents de botones en Live Activity deben conformar a **`LiveActivityIntent`** (e incluirse también en el target principal `Tharix`) para que iOS los ejecute dentro del proceso de la app en segundo plano reutilizando la conexión BLE activa, comunicando el estado resultante a `TharixWidgets` vía `App Group` (`group.com.tharix.controller`) y `ActivityKit`.

Implementa en conjunto con el target `TharixWidgets`:
1. **`AppIntents` (`TharixIntents.swift`, conformando a `LiveActivityIntent`):**
   - `ToggleContactIntent`: Consulta estado o alterna contacto (`ENCENDER`/`APAGAR`).
   - `StartEngineTimedIntent`: Ejecuta arranque temporizado seguro de **1.3 segundos** (`ARRANCAR` → esperar `1.3 s` → `ARRANCAR_SOLTAR`), replicando exactamente `TIMED_START_MS = 1300` de Android (usado en `MotoButtonDispatcher.java`).
   - `CutIgnitionIntent`: Envía `APAGAR`.
   - Exponerlos en `AppShortcutsProvider` en español: *"Enciende mi moto en Tharix"*, *"Arranca mi moto en Tharix"*, *"Apaga mi moto en Tharix"*.
2. **Live Activity & Dynamic Island (`TharixLiveActivity.swift` con `ActivityKit`):**
   - Se inicia automáticamente al pasar a `CONNECTED` (si el ajuste está activo) y finaliza al `DESCONECTAR` o `autoShutdown`.
   - **Dynamic Island (Compacta / Expandida) + Pantalla Bloqueada:**
     - Muestra logo Tharix, nombre de la moto, estado de conexión y contacto (`ON`/`OFF`).
     - En iOS 17+, incluye botones interactivos (`Button(intent:)`) para **Contacto ON/OFF** (`ToggleContactIntent`) y **Arrancar 1.3 s** (`StartEngineTimedIntent`) directamente sin salir de Google Maps/Waze ni desbloquear el iPhone.
3. **Centro de Control (`TharixControlWidgets.swift`, `@available(iOS 18.0, *)`):**
   - `ControlWidgetButton` para *Contacto ON/OFF* accesible desde el Centro de Control sobre cualquier app.

---

## 7. ESTRUCTURA DE ARCHIVOS RECOMENDADA EN `esp32-mobile-app/ios/`

```text
esp32-tcp-server-demo-main/esp32-mobile-app/ios/
├── Tharix.xcodeproj
├── Tharix/
│   ├── App/
│   │   ├── TharixApp.swift
│   │   └── Info.plist
│   ├── Theme/
│   │   ├── TharixColors.swift
│   │   ├── TharixButtonStyles.swift
│   │   └── TharixModifiers.swift
│   ├── Core/
│   │   ├── BLE/
│   │   │   ├── BLEConstants.swift
│   │   │   ├── BLEProtocolModels.swift
│   │   │   └── BLEMotoService.swift
│   │   ├── Security/
│   │   │   ├── KeychainStore.swift
│   │   │   ├── AppPreferences.swift
│   │   │   └── PinLockoutManager.swift
│   │   └── Haptics/
│   │       └── HapticsManager.swift
│   ├── ViewModels/
│   │   ├── PairingViewModel.swift
│   │   ├── CockpitViewModel.swift
│   │   └── SettingsViewModel.swift
│   ├── Views/
│   │   ├── Components/
│   │   │   ├── TharixSplashView.swift
│   │   │   ├── PinCellsView.swift
│   │   │   ├── PinNumpadView.swift
│   │   │   └── UnifiedDialView.swift
│   │   ├── PairingView.swift
│   │   ├── CockpitView.swift
│   │   └── SettingsView.swift
│   ├── Intents/
│   │   └── TharixIntents.swift
│   └── Resources/
│       └── Assets.xcassets
├── TharixWidgets/
│   ├── TharixLiveActivityAttributes.swift
│   ├── TharixLiveActivityWidget.swift
│   ├── TharixControlWidgets.swift
│   └── Info.plist
└── TharixTests/
    ├── BLEProtocolParserTests.swift
    ├── PinLockoutManagerTests.swift
    └── MotoReconnectionStateTests.swift
```

---

## 8. PLAN DE EJECUCIÓN PASO A PASO

Ejecuta la implementación en este orden verificando cada fase antes de avanzar:

1. **Fase 1 — Proyecto, Capabilities e Info.plist:**
   - Genera el proyecto Xcode (`xcodegen` o `project.pbxproj` limpio) en `esp32-tcp-server-demo-main/esp32-mobile-app/ios/`.
   - Configura `Info.plist` (`NSBluetoothAlwaysUsageDescription`, `UIBackgroundModes: ["bluetooth-central"]`, `NSSupportsLiveActivities = YES`), App Group `group.com.tharix.controller` y Keychain Sharing.
   - Copia los 5 assets PNG/JPG desde `android/app/src/main/res/drawable-nodpi/` a `Assets.xcassets`.
2. **Fase 2 — Design System y Háptica:**
   - Implementa `TharixColors`, `TharixButtonStyles` (escala `0.95` / `0.91`), `TharixSplashView` y `HapticsManager` con `CoreHaptics`.
3. **Fase 3 — Seguridad y BLE Transport:**
   - Implementa `KeychainStore`, `AppPreferences`, `PinLockoutManager` (rondas `4→20s`, `3→40s`, `1→3m`, `1→1h`) y `BLEMotoService` (protocolo `CoreBluetooth` con framing `\n`, State Restoration, cola serial de comandos + prioridad para `ARRANCAR_SOLTAR`, timeout 4 s).
   - Define un protocolo `MotoTransportProtocol` para poder inyectar un mock en los tests unitarios (sin incluir código mock en builds de producción).
4. **Fase 4 — ViewModels y Lógica de Reconexión:**
   - Implementa `PairingViewModel`, `CockpitViewModel` (ventana de microcortes `>= 3` fallos y `>= 17 s`, manejo de `itag_activo`, `otra_app_activa`, rechazo de PIN) y `SettingsViewModel`.
5. **Fase 5 — Vistas SwiftUI:**
   - Construye `PairingView`, `CockpitView` (con espaciado dinámico sobre faros y dial dual `< 375 ms` tap vs `>= 375 ms` arranque sostenido) y `SettingsView`.
6. **Fase 6 — Live Activity, AppIntents y ControlWidget:**
   - Implementa `TharixIntents`, `TharixLiveActivityWidget` y `TharixControlWidgets` conectados al `BLEMotoService` / estado compartido en App Group.
7. **Fase 7 — Pruebas Automáticas y Verificación:**
   - Escribe y ejecuta pruebas unitarias para:
     - Parsing JSON de todas las respuestas y mensajes fragmentados por MTU de 20 bytes.
     - Escalado exacto de penalización y tiempos de `PinLockoutManager`.
     - Máquina de estados de reconexión (`< 17 s` recupera sin apagar, `>= 17 s` + `>= 3` fallos dispara `autoShutdown`).
     - Garantía de envío de `ARRANCAR_SOLTAR` ante cancelación de gesto o desconexión.
   - Si estás ejecutando en macOS con Xcode instalado, compila con `xcodebuild` y corre `xcodebuild test` para garantizar cero errores y cero warnings; si estás en Windows/Linux, deja todo el proyecto compilable, revisado sintácticamente e indica los pasos exactos para abrirlo y firmarlo en Xcode.

---

## 9. RESTRICCIONES ESTRICTAS (PROHIBIDO HACER)

- **NO** uses Bluetooth Classic (`ExternalAccessory`) ni sockets TCP/HTTP; usa exclusivamente `CoreBluetooth` con los 4 UUIDs de `esp32IOS.ino`.
- **NO** guardes el PIN en `UserDefaults` ni en texto plano; usa **Keychain**.
- **NO** implementes trucos con `AVAudioSession` silencioso para interceptar botones de volumen en segundo plano.
- **NO** dejes nunca el relé de arranque colgado: cualquier interrupción de toque, cambio de `scenePhase`, arrastre fuera del botón o desconexión BLE mientras `arrancando` debe emitir `ARRANCAR_SOLTAR` y detener `CoreHaptics`.
- **NO** omitas los mensajes de estado o textos en español fieles a la experiencia de Tharix (`"Control inteligente para tu moto"`, `"PIN DE SEGURIDAD"`, `"Recordar dispositivo"`, `"Vincular y Entrar"`, `"Contacto: ON/OFF"`, `"⚡ Arrancando motor…"`, `"By THARIX 2026 — Todos los derechos reservados"`).
````
