/*
 * ============================================================
 *  esp32IOS.ino — THARIX Dual App (Android BT Classic + iOS BLE) + iTag + Modo Programación
 * ============================================================
 *  COMPATIBILIDAD:
 *    1. App Android existente (Tharix): Bluetooth Classic SPP (SerialBT) — sin cambios en la APK.
 *    2. App iOS futura (CoreBluetooth): BLE GATT Server con protocolo idéntico por texto/JSON.
 *    3. Llaves BLE iTag (1 y 2): Escaneo y conexión BLE Client excluyente con el modo App.
 *    4. Modo Programación (ESP-NOW cifrado AES-256-GCM): Comando PROG:<letra> desde BT o BLE.
 *
 *  PERFIL BLE GATT PARA iOS (CoreBluetooth):
 *    - Service UUID : 4faf0001-5448-4152-4958-000000000001
 *    - RX Char      : 4faf0002-5448-4152-4958-000000000001  (WRITE / WRITE_NR: iOS -> ESP32)
 *    - TX Char      : 4faf0003-5448-4152-4958-000000000001  (READ / NOTIFY: ESP32 -> iOS respuestas)
 *    - STATE Char   : 4faf0004-5448-4152-4958-000000000001  (READ / NOTIFY: ESP32 -> iOS estado vivo)
 *
 *  REQUISITOS EN ARDUINO IDE:
 *    - Placa            : ESP32 Dev Module (ESP32 clásico con BTDM; NO S2/S3/C3)
 *    - Partition Scheme : "Huge APP (3MB No OTA/1MB SPIFFS)"
 * ============================================================
 */

#include "sdkconfig.h"
#include "BluetoothSerial.h"
#include <BLEAddress.h>
#include <BLEAdvertisedDevice.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
// DEV: librerías del modo programación
#include <Preferences.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_system.h>
#if __has_include(<esp_mac.h>)
#include <esp_mac.h>
#endif
#include "mbedtls/gcm.h"
#include "mbedtls/md.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#if !defined(CONFIG_BT_ENABLED) || !defined(CONFIG_BLUEDROID_ENABLED)
#error "Bluetooth Classic y Bluedroid deben estar habilitados. Selecciona 'ESP32 Dev Module' en Herramientas -> Placa."
#endif

// ── DATOS DE FÁBRICA (se usan si no hay nada guardado en la memoria flash) ──
#define BT_NAME "Fabrilo"
#define PIN_SEGURIDAD "999077"                     // PIN de 6 caracteres (admite números y letras)
#define TARGET_MAC_ADDRESS_1 "5b:de:07:c2:92:dd"   // MAC del iTag 1
#define TARGET_MAC_ADDRESS_2 ""                    // MAC del iTag 2 ("" = sin segundo iTag)
#define LETRA_FABRICA 'C'                          // letra de programación de fábrica (A-Z)

// ── UUIDs BLE GATT PARA LA APP iOS ────────────────────────────
#define THARIX_SERVICE_UUID     "4faf0001-5448-4152-4958-000000000001"
#define THARIX_CHAR_RX_UUID     "4faf0002-5448-4152-4958-000000000001"
#define THARIX_CHAR_TX_UUID     "4faf0003-5448-4152-4958-000000000001"
#define THARIX_CHAR_STATE_UUID  "4faf0004-5448-4152-4958-000000000001"

// ── PINES GPIO Y RELÉS (LÓGICA INVERSA: LOW = ON) ─────────────
const int PIN_LED      = 2;
const int PIN_CONTACTO = 21;
const int PIN_ARRANQUE = 22;
#define RELE_ON(pin)  digitalWrite(pin, LOW)
#define RELE_OFF(pin) digitalWrite(pin, HIGH)

// ── TRANSPORTE ACTIVO DE LA APP ───────────────────────────────
enum AppTransport {
  TRANSPORT_NONE       = 0,
  TRANSPORT_BT_CLASSIC = 1,   // App Android actual (SPP)
  TRANSPORT_BLE        = 2    // App iOS (BLE GATT)
};

BluetoothSerial SerialBT;
SemaphoreHandle_t stateMutex = nullptr;

// Estado compartido de la moto
volatile AppTransport activeTransport = TRANSPORT_NONE;
bool btWasConnected    = false;
volatile bool btPinAutenticado  = false;
volatile bool blePinAutenticado = false;
bool systemActivated   = false;
bool estadoConectado   = false;
bool estadoContacto    = false;
bool estadoArrancando  = false;

// ============================================================
//  VARIABLES PARA CONTROL DE PRIORIDAD Y WATCHDOG
// ============================================================
bool appActive        = false; // Indica si una App (Android o iOS) está controlando
bool iTagActive       = false; // Indica si el iTag está controlando
bool autoStartEnabled = false; // Habilita/deshabilita el arranque automático (solo iTag)

// Watchdog de pérdida de señal y gracia ante microcortes
const unsigned long WATCHDOG_TIMEOUT_MS        = 20000; // 20 s sin heartbeat en BT Classic apaga la moto
const unsigned long BT_DISCONNECT_GRACE_MS     = 20000; // 20 s de gracia ante caída inesperada del enlace
const unsigned long BLE_STATE_PUSH_INTERVAL_MS = 5000;  // 5 s push de estado vivo hacia iOS

unsigned long lastBtActivityTime   = 0;
bool          heartbeatDetectado   = false;
unsigned long tiempoDesconexionBT  = 0;

// Estado BLE GATT (iOS)
#define BLE_CMD_MAX_LEN 96
#define BLE_QUEUE_LEN   8
struct BleCmdMsg {
  char text[BLE_CMD_MAX_LEN];
};

BLEServer         *pBleServer    = nullptr;
BLECharacteristic *pBleRxChar    = nullptr;
BLECharacteristic *pBleTxChar    = nullptr;
BLECharacteristic *pBleStateChar = nullptr;
BLE2902           *pBleTxCccd    = nullptr;
BLE2902           *pBleStateCccd = nullptr;
QueueHandle_t      bleCmdQueue   = nullptr;

volatile bool     bleClientConnected         = false;
volatile bool     bleDisconnectPending       = false;
volatile bool     bleRestartAdvPending       = false;
volatile bool     bleStarterSafetyCutPending = false;
volatile bool     bleStatePushPending        = false;
volatile uint16_t bleNegotiatedMtu           = 23;
unsigned long     bleLastActivityTime        = 0;
unsigned long     bleGraceStartTime          = 0;
unsigned long     lastBleStatePushTime       = 0;
char              bleRxBuf[BLE_CMD_MAX_LEN];
size_t            bleRxLen                   = 0;

// ============================================================
//  DEV: DATOS GUARDADOS EN FLASH + VARIABLES DEL MODO PROGRAMACIÓN
// ============================================================
String cfgBtName   = BT_NAME;               // nombre Bluetooth (Classic + BLE)
String cfgPin      = PIN_SEGURIDAD;         // PIN activo
String cfgItagMac  = TARGET_MAC_ADDRESS_1;  // MAC del iTag 1 activa
String cfgItagMac2 = TARGET_MAC_ADDRESS_2;  // MAC del iTag 2 activa ("" = ninguno)
char   cfgLetra    = LETRA_FABRICA;         // letra de programación activa

volatile bool devWindowActive  = false;    // ventana ESP-NOW abierta
volatile bool devOpenRequested = false;    // pedido de apertura (lo atiende loop)
unsigned long devWindowEnd         = 0;
unsigned long devEnfriamientoHasta = 0;
unsigned long devBloqueoHasta      = 0;
int           devFallosApertura    = 0;

void cargarConfig() {
  Preferences p;
  p.begin("tharix", false);
  cfgBtName   = p.getString("btname", BT_NAME);
  cfgPin      = p.getString("pin", PIN_SEGURIDAD);
  cfgItagMac  = p.getString("itag", TARGET_MAC_ADDRESS_1);
  cfgItagMac2 = p.getString("itag2", TARGET_MAC_ADDRESS_2);
  String l    = p.getString("letra", String(LETRA_FABRICA));
  p.end();
  cfgItagMac.toLowerCase();
  cfgItagMac2.toLowerCase();
  cfgLetra = (l.length() > 0) ? (char)toupper(l[0]) : LETRA_FABRICA;
}

String manejarProg(String letra);   // definida en PARTE 3
void forceDisconnectAll();

// ── Helpers de Mutex para acceso seguro entre Core 0 y Core 1 ──
inline void lockState() {
  if (stateMutex != nullptr) xSemaphoreTake(stateMutex, portMAX_DELAY);
}
inline void unlockState() {
  if (stateMutex != nullptr) xSemaphoreGive(stateMutex);
}

// ── Seguridad de Intentos y Bloqueo de PIN ───────────────────
int intentosFallidosRonda        = 0;
int nivelPenalizacion            = 0;
unsigned long tiempoBloqueoHasta = 0;

int obtenerMaxIntentosNivel(int nivel) {
  if (nivel == 0) return 4;
  if (nivel == 1) return 3;
  return 1; // nivel 2, 3, 4: 1 intento
}

unsigned long obtenerDuracionBloqueoMs(int nivel) {
  if (nivel == 1) return 20000UL;    // 20 segundos
  if (nivel == 2) return 40000UL;    // 40 segundos
  if (nivel == 3) return 180000UL;   // 3 minutos
  return 3600000UL;                  // 1 hora
}

// ── Apagado automático por pérdida de señal o desconexión ─────
void autoShutdown(const char *motivo) {
  lockState();
  if (iTagActive && !appActive) {
    unlockState();
    return;
  }

  estadoArrancando = false;
  RELE_OFF(PIN_ARRANQUE);
  estadoContacto = false;
  RELE_OFF(PIN_CONTACTO);
  digitalWrite(PIN_LED, LOW);

  estadoConectado    = false;
  systemActivated    = false;
  btPinAutenticado   = false;
  blePinAutenticado  = false;
  activeTransport    = TRANSPORT_NONE;
  appActive          = false;
  heartbeatDetectado = false;
  bleStatePushPending = true;
  unlockState();

  Serial.printf("[WATCHDOG] Shutdown App: %s\n", motivo);
}

String buildStatus() {
  lockState();
  bool c  = estadoConectado;
  bool k  = estadoContacto;
  bool a  = estadoArrancando;
  bool ap = appActive;
  unlockState();

  String j = "{";
  j += "\"conectado\":"  + String(c  ? "true" : "false") + ",";
  j += "\"contacto\":"   + String(k  ? "true" : "false") + ",";
  j += "\"arrancando\":" + String(a  ? "true" : "false") + ",";
  j += "\"modo\":" + String(ap ? "\"app\"" : "\"itag\"");
  j += "}";
  return j;
}

bool doConectar() {
  lockState();
  if (iTagActive) {
    unlockState();
    Serial.println("[App] ❌ iTag activo - No se puede conectar la App");
    return false;
  }
  systemActivated    = true;
  estadoConectado    = true;
  appActive          = true;
  autoStartEnabled   = false;
  lastBtActivityTime = millis();
  bleStatePushPending = true;
  unlockState();

  Serial.println("[App] Conectado — modo APP activo");
  return true;
}

void doEncender() {
  lockState();
  appActive          = true;
  systemActivated    = true;
  estadoConectado    = true;
  autoStartEnabled   = false;
  lastBtActivityTime = millis();

  estadoContacto     = true;
  RELE_ON(PIN_CONTACTO);
  digitalWrite(PIN_LED, HIGH);
  bleStatePushPending = true;
  unlockState();

  Serial.println("[App] Contacto ENCENDIDO");
}

void doArrancar(bool &conflicto) {
  lockState();
  appActive          = true;
  systemActivated    = true;
  estadoConectado    = true;
  autoStartEnabled   = false;
  lastBtActivityTime = millis();

  if (estadoArrancando) {
    conflicto = true;
    unlockState();
    return;
  }
  conflicto = false;
  estadoContacto   = true;
  RELE_ON(PIN_CONTACTO);
  digitalWrite(PIN_LED, HIGH);
  estadoArrancando = true;
  RELE_ON(PIN_ARRANQUE);
  bleStatePushPending = true;
  unlockState();

  Serial.println("[Arranque] Pin22 ON — esperando ARRANCAR_SOLTAR");
}

void doSoltarArranque() {
  lockState();
  lastBtActivityTime = millis();
  if (!estadoArrancando) {
    unlockState();
    return;
  }
  estadoArrancando = false;
  RELE_OFF(PIN_ARRANQUE);
  bleStatePushPending = true;
  unlockState();

  Serial.println("[Arranque] Pin22 OFF — soltado por el usuario");
}

void doApagar(AppTransport source) {
  lockState();
  if (estadoArrancando) {
    estadoArrancando = false;
    RELE_OFF(PIN_ARRANQUE);
  }
  estadoContacto = false;
  RELE_OFF(PIN_CONTACTO);
  digitalWrite(PIN_LED, LOW);

  if (source == TRANSPORT_BT_CLASSIC) {
    btPinAutenticado = true;
  } else if (source == TRANSPORT_BLE) {
    blePinAutenticado = true;
  }
  estadoConectado    = true;
  systemActivated    = true;
  appActive          = true;
  autoStartEnabled   = false;
  lastBtActivityTime = millis();
  heartbeatDetectado = false;
  bleStatePushPending = true;
  unlockState();

  Serial.println("[App] Moto apagada (contacto OFF) — Sesión y modo App MANTENIDOS");
}

// ── Envío de respuestas/estado por BLE GATT (iOS) ─────────────
void bleSendPayload(BLECharacteristic *pChar, BLE2902 *pCccd, const String &json) {
  if (!bleClientConnected || pChar == nullptr) return;
  String payload = json + "\n";

  // Si aún no habilitan Notify, actualizar el valor legible para READ y salir sin error
  if (pCccd != nullptr && !pCccd->getNotifications()) {
    pChar->setValue((uint8_t *)json.c_str(), json.length());
    return;
  }

  size_t totalLen = payload.length();
  uint16_t mtu = bleNegotiatedMtu;
  size_t maxChunk = (mtu > 23) ? (size_t)(mtu - 3) : 20;
  if (maxChunk < 20) maxChunk = 20;

  size_t offset = 0;
  while (offset < totalLen && bleClientConnected) {
    size_t len = totalLen - offset;
    if (len > maxChunk) len = maxChunk;
    pChar->setValue((uint8_t *)(payload.c_str() + offset), len);
    pChar->notify();
    offset += len;
    if (offset < totalLen) {
      vTaskDelay(10 / portTICK_PERIOD_MS);
    }
  }
}

void bleSendResponse(const String &resp) {
  bleSendPayload(pBleTxChar, pBleTxCccd, resp);
}

void blePushState() {
  if (!bleClientConnected || pBleStateChar == nullptr) return;
  String st = buildStatus();
  bleSendPayload(pBleStateChar, pBleStateCccd, st);
}

// ── Parser unificado para Android (BT Classic) e iOS (BLE) ────
String executeAppCommand(String cmd, AppTransport source) {
  cmd.trim();
  if (cmd.length() == 0) return "";

  if (source == TRANSPORT_BT_CLASSIC) {
    lastBtActivityTime = millis();
  } else if (source == TRANSPORT_BLE) {
    bleLastActivityTime = millis();
  }

  String resp;

  if (cmd.startsWith("PIN:")) {
    if (tiempoBloqueoHasta > 0) {
      if (millis() < tiempoBloqueoHasta) {
        unsigned long segRestantes = (tiempoBloqueoHasta - millis() + 999) / 1000;
        resp = "{\"ok\":false,\"error\":\"bloqueado\",\"segundos\":" + String(segRestantes) + "}";
        Serial.printf("[%s] PIN Rechazado: Sistema bloqueado (%lu s restantes)\n",
                      source == TRANSPORT_BLE ? "BLE" : "BT", segRestantes);
        return resp;
      } else {
        tiempoBloqueoHasta = 0;
      }
    }

    String pinRecibido = cmd.substring(4);
    pinRecibido.trim();

    if (pinRecibido == cfgPin) {
      // Evitar conflicto si el OTRO transporte tiene una sesión física abierta y autenticada
      bool btPhysicallyActive  = (activeTransport == TRANSPORT_BT_CLASSIC && SerialBT.hasClient() && SerialBT.connected() && btPinAutenticado);
      bool blePhysicallyActive = (activeTransport == TRANSPORT_BLE && bleClientConnected && blePinAutenticado);

      if (source == TRANSPORT_BT_CLASSIC && blePhysicallyActive) {
        Serial.println("[BT] Rechazado: App iOS/BLE ya conectada");
        return "{\"ok\":false,\"error\":\"otra_app_activa\"}";
      }
      if (source == TRANSPORT_BLE && btPhysicallyActive) {
        Serial.println("[BLE] Rechazado: App Android/BT ya conectada");
        return "{\"ok\":false,\"error\":\"otra_app_activa\"}";
      }

      lockState();
      if (source == TRANSPORT_BT_CLASSIC) {
        btPinAutenticado  = true;
        blePinAutenticado = false;
        bleDisconnectPending = false;
        bleGraceStartTime    = 0;
      } else {
        blePinAutenticado = true;
        btPinAutenticado  = false;
        btWasConnected    = false;
        tiempoDesconexionBT = 0;
        bleGraceStartTime   = 0;
      }
      activeTransport    = source;
      appActive          = true;
      estadoConectado    = true;
      systemActivated    = true;
      autoStartEnabled   = false;
      lastBtActivityTime = millis();
      bleLastActivityTime = millis();
      bleStatePushPending = true;
      unlockState();

      intentosFallidosRonda = 0;
      nivelPenalizacion     = 0;
      tiempoBloqueoHasta    = 0;

      resp = "{\"ok\":true,\"accion\":\"pin_ok\"}";
      Serial.printf("[%s] PIN correcto. Acceso concedido y Modo App ACTIVO.\n",
                    source == TRANSPORT_BLE ? "BLE" : "BT");
    } else {
      lockState();
      if (source == TRANSPORT_BT_CLASSIC) {
        btPinAutenticado = false;
      } else {
        blePinAutenticado = false;
      }
      unlockState();

      intentosFallidosRonda++;
      int maxPermitidos = obtenerMaxIntentosNivel(nivelPenalizacion);

      if (intentosFallidosRonda >= maxPermitidos) {
        nivelPenalizacion++;
        if (nivelPenalizacion > 4) nivelPenalizacion = 4;
        intentosFallidosRonda = 0;
        unsigned long duracionMs = obtenerDuracionBloqueoMs(nivelPenalizacion);
        tiempoBloqueoHasta = millis() + duracionMs;
        unsigned long segBloqueo = duracionMs / 1000;

        resp = "{\"ok\":false,\"error\":\"bloqueado\",\"segundos\":" + String(segBloqueo) + "}";
        Serial.printf("[%s] PIN Incorrecto. Limite alcanzado -> Bloqueo: %lu s (Nivel %d)\n",
                      source == TRANSPORT_BLE ? "BLE" : "BT", segBloqueo, nivelPenalizacion);
      } else {
        int restantes = maxPermitidos - intentosFallidosRonda;
        resp = "{\"ok\":false,\"error\":\"pin_incorrecto\",\"restantes\":" + String(restantes) + "}";
        Serial.printf("[%s] PIN Incorrecto -> Intentos restantes: %d\n",
                      source == TRANSPORT_BLE ? "BLE" : "BT", restantes);
      }
    }
    return resp;
  }

  // El segundo ESP32 "toca la puerta" con la letra para abrir el modo programación
  if (cmd.startsWith("PROG:")) {
    resp = manejarProg(cmd.substring(5));
    Serial.printf("[%lu] [%s] CMD=PROG -> %s\n", millis(),
                  source == TRANSPORT_BLE ? "BLE" : "BT", resp.c_str());
    return resp;
  }

  bool autenticado = (source == TRANSPORT_BT_CLASSIC) ? btPinAutenticado : blePinAutenticado;
  if (!autenticado || activeTransport != source) {
    return "{\"ok\":false,\"error\":\"no_autenticado\"}";
  }

  if (cmd == "STATUS") {
    if (source == TRANSPORT_BT_CLASSIC) heartbeatDetectado = true;
    resp = buildStatus();
  }
  else if (cmd == "HEARTBEAT") {
    if (source == TRANSPORT_BT_CLASSIC) heartbeatDetectado = true;
    resp = "{\"ok\":true,\"accion\":\"heartbeat\"}";
  }
  else if (cmd == "CONECTAR") {
    if (doConectar()) {
      resp = "{\"ok\":true,\"accion\":\"conectar\"}";
    } else {
      resp = "{\"ok\":false,\"error\":\"itag_activo\"}";
    }
  }
  else if (cmd == "ENCENDER")  { doEncender();        resp = "{\"ok\":true,\"accion\":\"encender\"}"; }
  else if (cmd == "APAGAR")    { doApagar(source);    resp = "{\"ok\":true,\"accion\":\"apagar\"}"; }
  else if (cmd == "DESCONECTAR") {
    autoShutdown("App: DESCONECTAR");
    resp = "{\"ok\":true,\"accion\":\"desconectar\"}";
  }
  else if (cmd == "ARRANCAR") {
    bool conflicto;
    doArrancar(conflicto);
    resp = conflicto
        ? "{\"ok\":false,\"error\":\"arranque_en_progreso\"}"
        : "{\"ok\":true,\"accion\":\"arrancar\"}";
  }
  else if (cmd == "ARRANCAR_SOLTAR") {
    doSoltarArranque();
    resp = "{\"ok\":true,\"accion\":\"arrancar_soltar\"}";
  }
  else {
    resp = "{\"ok\":false,\"error\":\"comando_desconocido\"}";
  }

  Serial.printf("[%lu] [%s] CMD=%s -> %s\n", millis(),
                source == TRANSPORT_BLE ? "BLE" : "BT", cmd.c_str(), resp.c_str());
  return resp;
}

TaskHandle_t TareaAppHandle;

void tareaApp(void *) {
  static String rxBufBt;

  for (;;) {
    // ── 0) Seguridad BLE: soltar arranque al instante si cayó la señal ──
    if (bleStarterSafetyCutPending) {
      bleStarterSafetyCutPending = false;
      doSoltarArranque();
      Serial.println("[BLE] ⚠️ Relé de arranque liberado por caída de enlace BLE");
    }

    // ── 1) Procesar cola de comandos BLE (iOS) ──────────────────────────
    if (bleCmdQueue != nullptr) {
      BleCmdMsg msg;
      while (xQueueReceive(bleCmdQueue, &msg, 0) == pdTRUE) {
        String resp = executeAppCommand(String(msg.text), TRANSPORT_BLE);
        if (resp.length() > 0) {
          bleSendResponse(resp);
        }
      }
    }

    // ── 2) Reiniciar advertising BLE de forma segura fuera del callback ─
    if (bleRestartAdvPending && !bleClientConnected && !devWindowActive) {
      bleRestartAdvPending = false;
      BLEDevice::startAdvertising();
      Serial.println("[BLE] Advertising reiniciado");
    }

    // ── 3) Gestión de desconexión y periodo de gracia BLE (iOS) ─────────
    if (bleClientConnected) {
      if (blePinAutenticado && activeTransport == TRANSPORT_BLE) {
        bleGraceStartTime = 0;
        bleDisconnectPending = false;
      } else if (activeTransport == TRANSPORT_BLE && bleGraceStartTime != 0 &&
                 (millis() - bleGraceStartTime >= BT_DISCONNECT_GRACE_MS)) {
        // Reconectó físicamente pero no re-autenticó el PIN dentro de la ventana de gracia
        autoShutdown("BLE iOS sin re-autenticación tras corte");
        bleGraceStartTime = 0;
        bleDisconnectPending = false;
      }

      // Enviar estado vivo cada 5 s mientras iOS esté conectado y autenticado
      if (activeTransport == TRANSPORT_BLE && blePinAutenticado) {
        unsigned long ahora = millis();
        if (bleStatePushPending || (ahora - lastBleStatePushTime >= BLE_STATE_PUSH_INTERVAL_MS)) {
          bleStatePushPending = false;
          lastBleStatePushTime = ahora;
          blePushState();
        }
      }
    } else if (bleDisconnectPending) {
      if (activeTransport == TRANSPORT_BLE) {
        if (!appActive && !systemActivated) {
          blePinAutenticado = false;
          activeTransport = TRANSPORT_NONE;
          bleGraceStartTime = 0;
          bleDisconnectPending = false;
        } else if (bleGraceStartTime == 0) {
          bleGraceStartTime = millis();
          Serial.printf("[BLE] Enlace BLE perdido — esperando hasta %lu s de gracia...\n",
                        BT_DISCONNECT_GRACE_MS / 1000);
        } else if (millis() - bleGraceStartTime >= BT_DISCONNECT_GRACE_MS) {
          autoShutdown("BLE iOS desconectado");
          bleGraceStartTime = 0;
          bleDisconnectPending = false;
        }
      } else {
        blePinAutenticado = false;
        bleGraceStartTime = 0;
        bleDisconnectPending = false;
      }
    }

    // ── 4) Bluetooth Classic SPP (App Android existente) ────────────────
    bool btNow = SerialBT.hasClient() && SerialBT.connected();

    if (btNow) {
      unsigned long ahora = millis();
      if (tiempoDesconexionBT != 0) {
        Serial.println("[BT] Conexión recuperada dentro del periodo de gracia");
        tiempoDesconexionBT = 0;
        if (ahora - lastBtActivityTime > WATCHDOG_TIMEOUT_MS - 5000UL) {
          if (ahora > WATCHDOG_TIMEOUT_MS - 5000UL) {
            lastBtActivityTime = ahora - (WATCHDOG_TIMEOUT_MS - 5000UL);
          } else {
            lastBtActivityTime = 0;
          }
        }
      }
      if (!btWasConnected) {
        btWasConnected = true;
        lastBtActivityTime = ahora;
      }

      while (SerialBT.available()) {
        char c = SerialBT.read();
        lastBtActivityTime = millis();
        if (c == '\n') {
          String resp = executeAppCommand(rxBufBt, TRANSPORT_BT_CLASSIC);
          if (resp.length() > 0) {
            SerialBT.println(resp);
          }
          rxBufBt = "";
        } else if (c != '\r') {
          rxBufBt += c;
          if (rxBufBt.length() > 64) rxBufBt = "";
        }
      }

      if (activeTransport == TRANSPORT_BT_CLASSIC && heartbeatDetectado &&
          (millis() - lastBtActivityTime > WATCHDOG_TIMEOUT_MS)) {
        Serial.printf("[WATCHDOG] Sin actividad BT por %lu ms\n", millis() - lastBtActivityTime);
        Serial.println("[WATCHDOG] Señal Bluetooth perdida (sin HEARTBEAT) — Apagando moto...");
        autoShutdown("Watchdog: Señal BT perdida");
        SerialBT.disconnect();
        btWasConnected = false;
        tiempoDesconexionBT = 0;
        rxBufBt = "";
      }
    } else if (btWasConnected) {
      if (activeTransport != TRANSPORT_BT_CLASSIC || (!appActive && !systemActivated)) {
        btWasConnected = false;
        btPinAutenticado = false;
        tiempoDesconexionBT = 0;
        rxBufBt = "";
      } else if (tiempoDesconexionBT == 0) {
        btPinAutenticado = false; // Exigir PIN nuevamente si reconecta en la ventana de gracia
        doSoltarArranque();       // Seguridad: liberar motor de arranque si se cayó el socket
        tiempoDesconexionBT = millis();
        rxBufBt = "";
        Serial.printf("[BT] Enlace BT perdido — esperando hasta %lu s de gracia...\n",
                      BT_DISCONNECT_GRACE_MS / 1000);
      } else if (millis() - tiempoDesconexionBT >= BT_DISCONNECT_GRACE_MS) {
        autoShutdown("BT App desconectado");
        btWasConnected = false;
        tiempoDesconexionBT = 0;
        rxBufBt = "";
      }
    }

    vTaskDelay(10 / portTICK_PERIOD_MS);
  }
}

void setup_app() {
  Serial.begin(115200);
  Serial.println("\n[THARIX_DUAL_ANDROID_IOS] Iniciando...");

  stateMutex  = xSemaphoreCreateMutex();
  bleCmdQueue = xQueueCreate(BLE_QUEUE_LEN, sizeof(BleCmdMsg));

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);

  cargarConfig();   // lee nombre, PIN, MAC de los iTags y letra guardados (o de fábrica)

  // IMPORTANTE: Iniciar SerialBT primero para levantar el controlador en modo BTDM (Classic + BLE)
  SerialBT.begin(cfgBtName);
  SerialBT.setTimeout(50);
  Serial.printf("[BT Classic] Listo → %s  (PIN: %s)\n", cfgBtName.c_str(), cfgPin.c_str());
}

// ============================================================
//  CALLBACKS DEL SERVIDOR BLE GATT (PARA iOS)
// ============================================================
class TharixBleServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *pServer) override {
    blePinAutenticado = false;
    bleClientConnected = true;
    bleDisconnectPending = false;
    bleLastActivityTime = millis();
    Serial.println("[BLE] Cliente iOS conectado al servidor GATT");
  }

  void onDisconnect(BLEServer *pServer) override {
    bleClientConnected = false;
    blePinAutenticado = false;
    bleNegotiatedMtu = 23;
    bleRxLen = 0;
    if (pBleTxCccd != nullptr) pBleTxCccd->setNotifications(false);
    if (pBleStateCccd != nullptr) pBleStateCccd->setNotifications(false);
    if (activeTransport == TRANSPORT_BLE && estadoArrancando) {
      bleStarterSafetyCutPending = true;
    }
    bleDisconnectPending = true;
    bleRestartAdvPending = true;
    Serial.println("[BLE] Cliente iOS desconectado");
  }

  void onMtuChanged(BLEServer *pServer, esp_ble_gatts_cb_param_t *param) override {
    if (param != nullptr && param->mtu.mtu >= 23) {
      bleNegotiatedMtu = param->mtu.mtu;
      Serial.printf("[BLE] MTU negociado con cliente: %u bytes\n", bleNegotiatedMtu);
    }
  }
};

class TharixBleRxCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pCharacteristic) override {
    const uint8_t *data = pCharacteristic->getData();
    size_t len = pCharacteristic->getLength();
    if (data == nullptr || len == 0) return;

    bleLastActivityTime = millis();
    bool hasNewline = false;
    for (size_t i = 0; i < len; i++) {
      if (data[i] == '\n' || data[i] == '\r') {
        hasNewline = true;
        break;
      }
    }

    // Permitir comandos directos sin '\n' (útil para nRF Connect, LightBlue o escrituras únicas)
    if (!hasNewline && bleRxLen == 0 && len < BLE_CMD_MAX_LEN) {
      BleCmdMsg msg;
      memcpy(msg.text, data, len);
      msg.text[len] = '\0';
      if (bleCmdQueue != nullptr) {
        xQueueSend(bleCmdQueue, &msg, 0);
      }
      return;
    }

    for (size_t i = 0; i < len; i++) {
      char c = (char)data[i];
      if (c == '\n') {
        if (bleRxLen > 0) {
          BleCmdMsg msg;
          memcpy(msg.text, bleRxBuf, bleRxLen);
          msg.text[bleRxLen] = '\0';
          bleRxLen = 0;
          if (bleCmdQueue != nullptr) {
            xQueueSend(bleCmdQueue, &msg, 0);
          }
        }
      } else if (c != '\r') {
        if (bleRxLen < BLE_CMD_MAX_LEN - 1) {
          bleRxBuf[bleRxLen++] = c;
        } else {
          bleRxLen = 0;
        }
      }
    }
  }
};

void setupBLEServer() {
  pBleServer = BLEDevice::createServer();
  pBleServer->setCallbacks(new TharixBleServerCallbacks());

  BLEService *pService = pBleServer->createService(THARIX_SERVICE_UUID);

  pBleRxChar = pService->createCharacteristic(
      THARIX_CHAR_RX_UUID,
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  pBleRxChar->setCallbacks(new TharixBleRxCallbacks());

  pBleTxChar = pService->createCharacteristic(
      THARIX_CHAR_TX_UUID,
      BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  pBleTxCccd = new BLE2902();
  pBleTxChar->addDescriptor(pBleTxCccd);
  pBleTxChar->setValue("{\"ok\":true,\"ready\":true}");

  pBleStateChar = pService->createCharacteristic(
      THARIX_CHAR_STATE_UUID,
      BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  pBleStateCccd = new BLE2902();
  pBleStateChar->addDescriptor(pBleStateCccd);
  String initialStatus = buildStatus();
  pBleStateChar->setValue((uint8_t *)initialStatus.c_str(), initialStatus.length());

  pService->start();

  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(THARIX_SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  // Parámetros recomendados por Apple para conexiones iOS rápidas y estables
  pAdvertising->setMinPreferred(0x06);
  pAdvertising->setMinPreferred(0x12);
  BLEDevice::startAdvertising();

  Serial.printf("[BLE Server] Anunciando servicio iOS como '%s' (%s)\n",
                cfgBtName.c_str(), THARIX_SERVICE_UUID);
}

// ============================================================
//  PARTE 2: VERSION ITAG — BLE CLIENT
// ============================================================
#define SCAN_DURATION              1      // Escaneo corto (1 s) para no bloquear Advertising BLE / Classic BT
#define SCAN_INTERVAL              1500
#define CONNECTION_TIMEOUT         3000
#define RECONNECT_DELAY            600    // Ventana libre entre escaneos para iOS y Android
#define PING_INTERVAL              3000
#define PING_TIMEOUT               2000
#define CONNECTION_VERIFY_INTERVAL 2000

// Tolerancia del iTag
#define CONTACT_GRACE_MS  12000   // espera antes de cortar el contacto si se pierde el iTag
#define ITAG_MAX_LENTOS   3       // lecturas lentas seguidas toleradas antes de desconectar

// ============================================================
//  VARIABLES PARA ARRANQUE AUTOMÁTICO (SOLO iTAG)
// ============================================================
bool autoStartPending    = false;
bool autoStartInProgress = false;
bool autoStartCompleted  = false;
unsigned long contactActivationTime = 0;
unsigned long startPulseStartTime   = 0;
bool startPulseActive = false;

enum SystemState {
  STATE_DISCONNECTED,
  STATE_SCANNING,
  STATE_DEVICE_FOUND,
  STATE_CONNECTING,
  STATE_CONNECTED,
  STATE_ERROR
};

struct ITagDevice {
  BLEAddress* address;
  esp_ble_addr_type_t addrType;   // tipo de dirección que anuncia el iTag
  BLEClient* pClient;
  bool isConnected;
  bool deviceFound;
  bool isConnecting;
  unsigned long connectionStartTime;
  unsigned long lastPingTime;
  unsigned long lastPingResponseTime;
  bool lastPingSuccessful;
  int pingRetryCount;
  unsigned long lastActivityTime;
};

ITagDevice iTags[2];
BLEScan* pBLEScan = nullptr;
bool anyDeviceFound = false;
bool isAnyConnected = false;
unsigned long lastScanTime = 0;
unsigned long lastConnectionVerify = 0;
unsigned long lastActivityTime = 0;
SystemState currentState = STATE_DISCONNECTED;
int currentConnectingIndex = -1;

// Control de gracia y limpieza diferida
unsigned long linkLostTime = 0;
volatile bool pendingCleanup[2] = {false, false};

void setContactPin(int state);
void cleanupBLEClient(int index);
void initializeBLE();
void startBLEScan();
bool connectToDevice(int index);
void checkSystemStability();
void handleDisconnectedState(unsigned long currentTime);
void handleScanningState(unsigned long currentTime);
void handleDeviceFoundState();
void handleConnectingState(unsigned long currentTime);
void handleConnectedState(unsigned long currentTime);
void handleErrorState(unsigned long currentTime);
bool performGATTPing(int index);
void verifyRealConnection(unsigned long currentTime);
void forceDisconnectIfTagOff();
void forceDisconnect(int index);
void checkAllConnections();
void processAutoStart(unsigned long currentTime);
void cortarContactoITag();

void _setContactPinUnlocked(int state) {
  if (appActive) {
    Serial.println("⚠️ App activa - iTag no puede controlar los pines");
    return;
  }
  digitalWrite(PIN_CONTACTO, state);
  if (state == LOW) {
    iTagActive = true;
    autoStartEnabled = true;
    estadoContacto = true;
    Serial.println("🔓 CONTACTO ACTIVADO por iTag (PIN21 = LOW)");
  } else {
    iTagActive = false;
    autoStartEnabled = false;
    estadoContacto = false;
    Serial.println("🔒 CONTACTO DESACTIVADO por iTag (PIN21 = HIGH)");
  }
  bleStatePushPending = true;
}

void setContactPin(int state) {
  lockState();
  _setContactPinUnlocked(state);
  unlockState();
}

// Corte real del contacto por iTag
void cortarContactoITag() {
  lockState();
  _setContactPinUnlocked(HIGH);
  if (!appActive) {
    RELE_OFF(PIN_ARRANQUE);
    estadoArrancando = false;
    digitalWrite(PIN_LED, LOW);
  }
  startPulseActive = false;
  autoStartCompleted = false;
  autoStartPending = false;
  autoStartInProgress = false;
  autoStartEnabled = false;
  unlockState();
}

// ============================================================
//  FUNCIÓN DE ARRANQUE AUTOMÁTICO (SOLO PARA iTAG)
// ============================================================
void processAutoStart(unsigned long currentTime) {
  if (startPulseActive && (appActive || !autoStartEnabled)) {
    lockState();
    if (!estadoArrancando) RELE_OFF(PIN_ARRANQUE);
    unlockState();
    startPulseActive = false;
    autoStartInProgress = false;
    return;
  }

  if (appActive || !autoStartEnabled) {
    return;
  }

  if (linkLostTime != 0) {
    return;
  }

  bool contactIsActive = (digitalRead(PIN_CONTACTO) == LOW);

  if (contactIsActive && !autoStartCompleted && !autoStartPending && !autoStartInProgress && !startPulseActive) {
    Serial.println("🚀 [iTag] Contacto activado - Iniciando arranque automático en 6 segundos...");
    autoStartPending = true;
    contactActivationTime = currentTime;
    return;
  }

  if (autoStartPending && (currentTime - contactActivationTime >= 6000)) {
    Serial.println("⏰ [iTag] Tiempo cumplido - Activando arranque por 1 segundo");
    autoStartPending = false;
    autoStartInProgress = true;

    RELE_ON(PIN_ARRANQUE);
    startPulseActive = true;
    startPulseStartTime = currentTime;
    Serial.println("🔧 [iTag] PIN22 activado (LOW)");
    return;
  }

  if (startPulseActive && (currentTime - startPulseStartTime >= 1000)) {
    Serial.println("⏰ [iTag] 1 segundo cumplido - Desactivando arranque");
    RELE_OFF(PIN_ARRANQUE);
    startPulseActive = false;
    autoStartInProgress = false;
    autoStartCompleted = true;
    Serial.println("🔧 [iTag] PIN22 desactivado (HIGH)");
    Serial.println("✅ [iTag] Secuencia de arranque automático COMPLETADA");
    return;
  }

  if (!contactIsActive) {
    if (autoStartPending || autoStartInProgress || startPulseActive || autoStartCompleted) {
      if (autoStartPending || autoStartInProgress || startPulseActive) {
        Serial.println("⚠️ [iTag] Contacto desactivado - Cancelando secuencia de arranque");
      }
      autoStartPending = false;
      autoStartInProgress = false;
      autoStartCompleted = false;
      if (startPulseActive) {
        RELE_OFF(PIN_ARRANQUE);
        startPulseActive = false;
      }
    }
  }
}

// Helper: pausa el escaneo de iTag mientras una app está autenticándose (máx 15 s) o ya activa
inline bool isPhoneBusyForScan() {
  unsigned long now = millis();
  bool bleAuthenticating = bleClientConnected && !blePinAutenticado && (now - bleLastActivityTime < 15000UL);
  bool btOpen = SerialBT.hasClient() && SerialBT.connected();
  bool btAuthenticating = btOpen && !btPinAutenticado && (now - lastBtActivityTime < 15000UL);
  return appActive || bleAuthenticating || btAuthenticating;
}

class MyAdvertisedDeviceCallbacks : public BLEAdvertisedDeviceCallbacks {
  void onResult(BLEAdvertisedDevice advertisedDevice) {
    if (isPhoneBusyForScan()) {
      return;
    }

    for (int i = 0; i < 2; i++) {
      if (!iTags[i].isConnected && !iTags[i].isConnecting &&
          iTags[i].address && advertisedDevice.getAddress().equals(*(iTags[i].address))) {
        Serial.print("✅ iTag ");
        Serial.print(i + 1);
        Serial.println(" detectado durante escaneo!");
        iTags[i].addrType = (esp_ble_addr_type_t)advertisedDevice.getAddressType();
        advertisedDevice.getScan()->stop();
        anyDeviceFound = true;
        iTags[i].deviceFound = true;
        currentState = STATE_DEVICE_FOUND;
        lastActivityTime = millis();
        break;
      }
    }
  }
};

void forceDisconnect(int index) {
  Serial.print("🔄 Forzando desconexión del iTag ");
  Serial.println(index + 1);

  iTags[index].isConnected = false;
  iTags[index].isConnecting = false;
  iTags[index].lastPingSuccessful = false;
  iTags[index].pingRetryCount = 0;

  if (iTags[index].pClient) {
    try {
      if (iTags[index].pClient->isConnected()) {
        iTags[index].pClient->disconnect();
      }
      delay(100);
      delete iTags[index].pClient;
      iTags[index].pClient = nullptr;
    } catch (const std::exception& e) {
      Serial.println("⚠️ Error durante limpieza de cliente BLE");
    }
  }

  checkAllConnections();
}

void forceDisconnectAll() {
  for (int i = 0; i < 2; i++) {
    if (iTags[i].isConnected || iTags[i].pClient) {
      forceDisconnect(i);
    }
  }
}

void checkAllConnections() {
  if (appActive) {
    return;
  }

  bool anyConnected = false;
  for (int i = 0; i < 2; i++) {
    if (iTags[i].isConnected) {
      anyConnected = true;
      break;
    }
  }

  isAnyConnected = anyConnected;

  if (!isAnyConnected) {
    if (currentState != STATE_DISCONNECTED) {
      currentState = STATE_DISCONNECTED;
      if (iTagActive) {
        linkLostTime = millis();
        if (startPulseActive) { RELE_OFF(PIN_ARRANQUE); startPulseActive = false; }
        autoStartPending = false;
        autoStartInProgress = false;
        Serial.println("⚠️ [iTag] Señal perdida - esperando antes de cortar contacto");
      } else {
        cortarContactoITag();
      }
    }
  } else {
    linkLostTime = 0;
    if (currentState != STATE_CONNECTED) {
      currentState = STATE_CONNECTED;
      setContactPin(LOW);
      digitalWrite(PIN_LED, HIGH);
    }
  }
}

class MyClientCallback : public BLEClientCallbacks {
private:
  int tagIndex;

public:
  MyClientCallback(int index) : tagIndex(index) {}

  void onConnect(BLEClient* pclient) {
    if (appActive) {
      Serial.println("⚠️ App activa - Desconectando iTag");
      pclient->disconnect();
      return;
    }

    Serial.print("🔗 Conectado al iTag ");
    Serial.print(tagIndex + 1);
    Serial.println(" exitosamente");

    iTags[tagIndex].isConnected = true;
    iTags[tagIndex].isConnecting = false;
    iTags[tagIndex].lastActivityTime = millis();
    iTags[tagIndex].lastPingTime = millis();
    iTags[tagIndex].lastPingResponseTime = millis();
    iTags[tagIndex].lastPingSuccessful = true;
    iTags[tagIndex].pingRetryCount = 0;

    checkAllConnections();
  }

  void onDisconnect(BLEClient* pclient) {
    Serial.print("⚠️ Desconectado del iTag ");
    Serial.println(tagIndex + 1);
    iTags[tagIndex].isConnected = false;
    iTags[tagIndex].isConnecting = false;
    pendingCleanup[tagIndex] = true;
  }
};

void cleanupBLEClient(int index) {
  if (iTags[index].pClient) {
    try {
      if (iTags[index].pClient->isConnected()) {
        iTags[index].pClient->disconnect();
      }
      delay(100);
      delete iTags[index].pClient;
      iTags[index].pClient = nullptr;
    } catch (const std::exception& e) {
      Serial.println("⚠️ Error durante limpieza de cliente BLE");
    }
  }
  iTags[index].isConnected = false;
}

void initializeBLE() {
  try {
    // Usar el mismo nombre configurado (cfgBtName) para que iOS identifique la moto
    BLEDevice::init(cfgBtName.c_str());
    BLEDevice::setMTU(247);

    // 1) Iniciar Servidor BLE GATT (iOS)
    setupBLEServer();

    // 2) Configurar Escáner BLE Client (iTags) con ciclo de trabajo compartido (50%)
    pBLEScan = BLEDevice::getScan();
    pBLEScan->setAdvertisedDeviceCallbacks(new MyAdvertisedDeviceCallbacks());
    pBLEScan->setActiveScan(true);
    pBLEScan->setInterval(160);   // Compartido amistosamente con Advertising BLE y Classic BT
    pBLEScan->setWindow(80);

    iTags[0].address = new BLEAddress(cfgItagMac.c_str());
    iTags[0].pClient = nullptr;
    iTags[0].isConnected = false;
    iTags[0].deviceFound = false;
    iTags[0].isConnecting = false;
    iTags[0].connectionStartTime = 0;
    iTags[0].lastPingTime = 0;
    iTags[0].lastPingResponseTime = 0;
    iTags[0].lastPingSuccessful = true;
    iTags[0].pingRetryCount = 0;
    iTags[0].lastActivityTime = 0;

    if (cfgItagMac2.length() > 0) {
      iTags[1].address = new BLEAddress(cfgItagMac2.c_str());
    } else {
      iTags[1].address = nullptr;
    }
    iTags[1].pClient = nullptr;
    iTags[1].isConnected = false;
    iTags[1].deviceFound = false;
    iTags[1].isConnecting = false;
    iTags[1].connectionStartTime = 0;
    iTags[1].lastPingTime = 0;
    iTags[1].lastPingResponseTime = 0;
    iTags[1].lastPingSuccessful = true;
    iTags[1].pingRetryCount = 0;
    iTags[1].lastActivityTime = 0;

    Serial.println("✅ BLE Server (iOS) + BLE Client (iTag) inicializados correctamente");
  } catch (const std::exception& e) {
    Serial.println("❌ Error crítico inicializando BLE");
    currentState = STATE_ERROR;
  }
}

void startBLEScan() {
  if (devWindowActive || isPhoneBusyForScan()) {
    return;
  }

  if (pBLEScan && currentState != STATE_SCANNING) {
    anyDeviceFound = false;
    for (int i = 0; i < 2; i++) {
      iTags[i].deviceFound = false;
    }
    currentState = STATE_SCANNING;
    lastScanTime = millis();
    Serial.println("🔍 Escaneando dispositivos BLE (iTag)...");

    try {
      pBLEScan->start(SCAN_DURATION, false);
      pBLEScan->clearResults();
      if (currentState == STATE_SCANNING) currentState = STATE_DISCONNECTED;
    } catch (const std::exception& e) {
      Serial.println("❌ Error durante el escaneo BLE");
      currentState = STATE_ERROR;
    }
  }
}

bool connectToDevice(int index) {
  if (isPhoneBusyForScan()) {
    return false;
  }

  if (!iTags[index].pClient) {
    iTags[index].pClient = BLEDevice::createClient();
    if (!iTags[index].pClient) {
      Serial.print("❌ Error creando cliente BLE para iTag ");
      Serial.println(index + 1);
      return false;
    }
    static MyClientCallback* callbacks[2] = {nullptr, nullptr};
    if (!callbacks[index]) callbacks[index] = new MyClientCallback(index);
    iTags[index].pClient->setClientCallbacks(callbacks[index]);
  }

  Serial.print("🔗 Intentando conectar a iTag ");
  Serial.print(index + 1);
  Serial.print(": ");
  Serial.println(iTags[index].address->toString().c_str());

  try {
    if (iTags[index].pClient->connect(*(iTags[index].address), iTags[index].addrType)) {
      iTags[index].connectionStartTime = millis();
      iTags[index].isConnecting = true;
      iTags[index].lastActivityTime = millis();
      Serial.print("✅ Conexión BLE establecida con iTag ");
      Serial.println(index + 1);
      return true;
    }
  } catch (const std::exception& e) {
    Serial.print("❌ Excepción durante conexión BLE con iTag ");
    Serial.println(index + 1);
  }

  Serial.print("❌ Falló la conexión BLE con iTag ");
  Serial.println(index + 1);
  return false;
}

bool performGATTPing(int index) {
  if (appActive) {
    return false;
  }

  static int pingsLentos[2] = {0, 0};

  if (iTags[index].pClient && iTags[index].pClient->isConnected()) {
    try {
      unsigned long pingStart = millis();
      int rssi = iTags[index].pClient->getRssi();
      unsigned long pingDuration = millis() - pingStart;

      Serial.print("📡 Ping GATT iTag ");
      Serial.print(index + 1);
      Serial.print(" - RSSI: ");
      Serial.print(rssi);
      Serial.print(" dBm, Tiempo: ");
      Serial.print(pingDuration);
      Serial.println(" ms");

      iTags[index].lastPingResponseTime = millis();
      iTags[index].lastPingSuccessful = true;
      iTags[index].pingRetryCount = 0;

      if (pingDuration > PING_TIMEOUT) {
        pingsLentos[index]++;
        Serial.printf("⚠️ Ping lento en iTag %d (%d seguidos)\n", index + 1, pingsLentos[index]);
        return pingsLentos[index] < ITAG_MAX_LENTOS;
      }

      pingsLentos[index] = 0;
      return true;
    } catch (...) {
      Serial.print("❌ Error en ping GATT iTag ");
      Serial.println(index + 1);
      iTags[index].lastPingSuccessful = false;
      iTags[index].pingRetryCount++;
      return false;
    }
  }
  return false;
}

void verifyRealConnection(unsigned long currentTime) {
  if (appActive) {
    return;
  }

  static int lentasSeguidas[2] = {0, 0};

  if (currentTime - lastConnectionVerify > CONNECTION_VERIFY_INTERVAL) {
    lastConnectionVerify = currentTime;

    for (int i = 0; i < 2; i++) {
      if (iTags[i].isConnected && iTags[i].pClient) {
        bool connectionIsReal = false;

        try {
          if (iTags[i].pClient->isConnected()) {
            unsigned long verifyStart = millis();
            iTags[i].pClient->getRssi();
            unsigned long verifyTime = millis() - verifyStart;

            if (verifyTime < 1000) {
              lentasSeguidas[i] = 0;
              connectionIsReal = true;
            } else {
              lentasSeguidas[i]++;
              Serial.printf("⚠️ Verificación lenta en iTag %d (%d seguidas)\n", i + 1, lentasSeguidas[i]);
              connectionIsReal = (lentasSeguidas[i] < ITAG_MAX_LENTOS);
            }
          }
        } catch (...) {
          Serial.print("❌ Error en verificación de conexión iTag ");
          Serial.println(i + 1);
        }

        if (!connectionIsReal) {
          Serial.print("🚨 Conexión BLE ZOMBIE detectada en iTag ");
          Serial.println(i + 1);
          lentasSeguidas[i] = 0;
          forceDisconnect(i);
        }
      }
    }
  }
}

void forceDisconnectIfTagOff() {
  if (appActive) {
    return;
  }

  unsigned long currentTime = millis();

  for (int i = 0; i < 2; i++) {
    if (iTags[i].isConnected) {
      if (!iTags[i].lastPingSuccessful && iTags[i].pingRetryCount >= 2) {
        Serial.print("🚨 Sin respuesta a pings - iTag ");
        Serial.print(i + 1);
        Serial.println(" probablemente apagado");
        forceDisconnect(i);
        continue;
      }

      if (currentTime - iTags[i].lastPingResponseTime > PING_TIMEOUT * 3) {
        Serial.print("🚨 Timeout de respuesta excedido - iTag ");
        Serial.println(i + 1);
        forceDisconnect(i);
        continue;
      }

      if (currentTime - iTags[i].lastPingTime > PING_INTERVAL) {
        iTags[i].lastPingTime = currentTime;
        if (!performGATTPing(i)) {
          Serial.print("🚨 Ping fallido - iTag ");
          Serial.println(i + 1);
          forceDisconnect(i);
        }
      }
    }
  }
}

void checkSystemStability() {
  static unsigned long lastStabilityCheck = 0;
  unsigned long currentTime = millis();

  if (currentTime - lastStabilityCheck > 10000) {
    lastStabilityCheck = currentTime;

    if (appActive) {
      Serial.printf("📱 Modo APP activo (%s)\n",
                    activeTransport == TRANSPORT_BLE ? "iOS BLE" : "Android BT Classic");
    } else if (isAnyConnected) {
      Serial.println("💚 Modo iTag activo - CONECTADO");
      for (int i = 0; i < 2; i++) {
        if (iTags[i].isConnected) {
          Serial.print("   iTag ");
          Serial.print(i + 1);
          Serial.println(": CONECTADO");
        }
      }
    } else if (currentState == STATE_DISCONNECTED) {
      Serial.println("🔍 Sistema en BÚSQUEDA - Estable");
    }
  }
}

void handleDisconnectedState(unsigned long currentTime) {
  if (devWindowActive || isPhoneBusyForScan()) {
    return;
  }

  static unsigned long lastDisconnectAction = 0;

  if (currentTime - lastDisconnectAction > RECONNECT_DELAY) {
    lastDisconnectAction = currentTime;
    startBLEScan();
  }
}

void handleScanningState(unsigned long currentTime) {
  if (isPhoneBusyForScan()) {
    currentState = STATE_DISCONNECTED;
    return;
  }

  if (currentTime - lastScanTime > (SCAN_DURATION * 1000 + 500)) {
    if (currentTime - lastScanTime > (SCAN_DURATION * 1000 + SCAN_INTERVAL)) {
      anyDeviceFound = false;
      for (int i = 0; i < 2; i++) {
        iTags[i].deviceFound = false;
      }
      currentState = isAnyConnected ? STATE_CONNECTED : STATE_DISCONNECTED;
    }
  }
}

void handleDeviceFoundState() {
  if (isPhoneBusyForScan()) {
    currentState = STATE_DISCONNECTED;
    return;
  }

  for (int i = 0; i < 2; i++) {
    if (iTags[i].deviceFound && !iTags[i].isConnected) {
      Serial.print("🎯 iTag ");
      Serial.print(i + 1);
      Serial.println(" encontrado, iniciando conexión...");
      iTags[i].deviceFound = false;
      currentConnectingIndex = i;

      if (connectToDevice(i)) {
        currentState = STATE_CONNECTING;
        return;
      }
    }
  }

  Serial.println("❌ Falló el intento de conexión");
  delay(RECONNECT_DELAY);
  currentState = STATE_DISCONNECTED;
}

void handleConnectingState(unsigned long currentTime) {
  if (isPhoneBusyForScan()) {
    currentState = STATE_DISCONNECTED;
    return;
  }

  if (currentConnectingIndex >= 0) {
    if (currentTime - iTags[currentConnectingIndex].connectionStartTime > CONNECTION_TIMEOUT) {
      Serial.print("⏰ Timeout de conexión alcanzado para iTag ");
      Serial.println(currentConnectingIndex + 1);
      forceDisconnect(currentConnectingIndex);
      currentConnectingIndex = -1;
      currentState = STATE_DISCONNECTED;
      return;
    }
  }

  if (isAnyConnected) {
    Serial.println("✅ Conexión verificada y estable");
    currentState = STATE_CONNECTED;
    currentConnectingIndex = -1;
  }
}

void handleConnectedState(unsigned long currentTime) {
  if (appActive) {
    currentState = STATE_DISCONNECTED;
    return;
  }

  static unsigned long lastStatePrint = 0;
  if (currentTime - lastStatePrint > 15000) {
    lastStatePrint = currentTime;
    Serial.println("🔗 Estado: SISTEMA ACTIVO (iTag)");
    for (int i = 0; i < 2; i++) {
      if (iTags[i].isConnected) {
        Serial.print("   - iTag ");
        Serial.print(i + 1);
        Serial.println(" CONECTADO");
      }
    }
  }
}

void handleErrorState(unsigned long currentTime) {
  static unsigned long lastErrorRecovery = 0;

  if (currentTime - lastErrorRecovery > 5000) {
    lastErrorRecovery = currentTime;
    Serial.println("🛑 Recuperando estado BLE de iTag (sin tumbar SerialBT ni BLEServer)...");
    forceDisconnectAll();
    if (pBLEScan != nullptr) {
      pBLEScan->stop();
      pBLEScan->clearResults();
    }
    currentState = STATE_DISCONNECTED;
    bleRestartAdvPending = true;
  }
}

// ============================================================
//  PARTE 3: MODO PROGRAMACIÓN
//  El segundo ESP32 despierta este modo con la letra,
//  y luego manda los datos nuevos por ESP-NOW, cifrados.
// ============================================================
#define SECRETO_PRODUCTO     "TXAC"    // misma frase en las dos placas (CÁMBIALA)
#define DEV_VENTANA_MS       60000UL   // la ventana dura 60 s
#define DEV_COOLDOWN_MS      30000UL   // espera mínima entre ventanas
#define DEV_RETO_VIDA_MS     15000UL   // el reto vale 15 s y se usa una sola vez
#define DEV_CANAL_WIFI       1         // mismo canal en la moto y en el segundo ESP32
#define DEV_MIN_HEAP         60000     // memoria libre mínima para abrir la ventana

#define DEV_MSG_HELLO      1
#define DEV_MSG_CHALLENGE  2
#define DEV_MSG_CONFIG     3
#define DEV_MSG_ACK        4

uint8_t devKey[32];

struct PaqueteDev {
  uint8_t mac[6];
  uint8_t len;
  uint8_t data[250];
};
PaqueteDev devRx;
volatile bool devRxPendiente = false;

uint8_t devNonce[12];
bool devNonceValido = false;
unsigned long devNonceTime = 0;
unsigned long devUltimoHello = 0;
int devFallos = 0;
unsigned long devRebootAt = 0;

bool nombreValido(const String &s) {
  if (s.length() < 3 || s.length() > 24) return false;
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c < 32 || c > 126 || c == '|') return false;
  }
  return true;
}

bool pinValido(const String &s) {
  if (s.length() < 4 || s.length() > 16) return false;
  for (unsigned int i = 0; i < s.length(); i++) {
    if (!isAlphaNumeric(s[i])) return false;
  }
  return true;
}

bool macValida(const String &s) {
  if (s.length() != 17) return false;
  for (int i = 0; i < 17; i++) {
    char c = s[i];
    if (i % 3 == 2) {
      if (c != ':') return false;
    } else if (!isHexadecimalDigit(c)) {
      return false;
    }
  }
  return true;
}

bool letraValida(char c) {
  return (c >= 'A' && c <= 'Z');
}

void derivarClave(const String &secreto, uint8_t *key) {
  const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  const uint8_t *pw = (const uint8_t *)secreto.c_str();
  size_t pwLen = secreto.length();
  const uint8_t sal[] = "THARIX-v1";
  uint8_t a[32];
  uint8_t b[32];
  mbedtls_md_hmac(info, sal, sizeof(sal) - 1, pw, pwLen, a);
  for (int i = 0; i < 5000; i++) {
    mbedtls_md_hmac(info, a, 32, pw, pwLen, b);
    memcpy(a, b, 32);
  }
  memcpy(key, a, 32);
}

String construirSecreto() {
  String m = cfgItagMac;
  m.toLowerCase();
  return String(SECRETO_PRODUCTO) + "|" + cfgBtName + "|" + cfgPin + "|" + m + "|" + String(cfgLetra);
}

bool gcmAbrir(const uint8_t *key, const uint8_t *iv, const uint8_t *aad, size_t aadLen,
              const uint8_t *ct, size_t ctLen, const uint8_t *tag, uint8_t *pt) {
  mbedtls_gcm_context ctx;
  mbedtls_gcm_init(&ctx);
  int r = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256);
  if (r == 0) r = mbedtls_gcm_auth_decrypt(&ctx, ctLen, iv, 12, aad, aadLen, tag, 16, ct, pt);
  mbedtls_gcm_free(&ctx);
  return r == 0;
}

bool gcmSellar(const uint8_t *key, const uint8_t *iv, const uint8_t *aad, size_t aadLen,
               const uint8_t *pt, size_t ptLen, uint8_t *ct, uint8_t *tag) {
  mbedtls_gcm_context ctx;
  mbedtls_gcm_init(&ctx);
  int r = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256);
  if (r == 0) r = mbedtls_gcm_crypt_and_tag(&ctx, MBEDTLS_GCM_ENCRYPT, ptLen, iv, 12, aad, aadLen, pt, ct, 16, tag);
  mbedtls_gcm_free(&ctx);
  return r == 0;
}

void devGuardarPaquete(const uint8_t *mac, const uint8_t *data, int len) {
  if (devRxPendiente || len <= 0 || len > 250) return;
  memcpy(devRx.mac, mac, 6);
  memcpy(devRx.data, data, len);
  devRx.len = (uint8_t)len;
  devRxPendiente = true;
}

#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
void devOnRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  devGuardarPaquete(info->src_addr, data, len);
}
#else
void devOnRecv(const uint8_t *mac, const uint8_t *data, int len) {
  devGuardarPaquete(mac, data, len);
}
#endif

void devAgregarPeer(const uint8_t *mac) {
  if (esp_now_is_peer_exist(mac)) return;
  esp_now_peer_info_t peer;
  memset(&peer, 0, sizeof(peer));
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = DEV_CANAL_WIFI;
  peer.encrypt = false;
  peer.ifidx = WIFI_IF_STA;
  esp_now_add_peer(&peer);
}

bool devAbrirVentana() {
  Serial.printf("[PROG] Preparando ventana. Memoria libre: %u\n", (unsigned)ESP.getFreeHeap());
  if (!bleClientConnected) {
    BLEDevice::getAdvertising()->stop();
  }
  derivarClave(construirSecreto(), devKey);

  WiFi.mode(WIFI_STA);
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(DEV_CANAL_WIFI, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);

  if (esp_now_init() != ESP_OK) {
    Serial.println("[PROG] ❌ esp_now_init falló");
    WiFi.mode(WIFI_OFF);
    bleRestartAdvPending = true;
    return false;
  }
  esp_now_register_recv_cb(devOnRecv);

  devNonceValido = false;
  devFallos = 0;
  devRxPendiente = false;
  devWindowEnd = millis() + DEV_VENTANA_MS;
  devWindowActive = true;
  Serial.printf("[PROG] ✅ Ventana ABIERTA por %lu s. Memoria libre: %u\n",
                DEV_VENTANA_MS / 1000, (unsigned)ESP.getFreeHeap());
  return true;
}

void devCerrarVentana(const char *motivo) {
  Serial.printf("[PROG] Cerrando ventana: %s\n", motivo);
  esp_now_unregister_recv_cb();
  esp_now_deinit();
  WiFi.mode(WIFI_OFF);
  devWindowActive = false;
  devNonceValido = false;
  devEnfriamientoHasta = millis() + DEV_COOLDOWN_MS;
  bleRestartAdvPending = true;
  Serial.printf("[PROG] Memoria libre: %u\n", (unsigned)ESP.getFreeHeap());
}

void devRegistrarFallo() {
  devFallos++;
  if (devFallos >= 3) devCerrarVentana("demasiados intentos fallidos");
}

String manejarProg(String letra) {
  letra.trim();
  letra.toUpperCase();
  unsigned long ahora = millis();

  if (devBloqueoHasta != 0 && ahora < devBloqueoHasta)
    return "{\"ok\":false,\"error\":\"bloqueado\"}";

  if (letra.length() != 1 || letra[0] != cfgLetra) {
    devFallosApertura++;
    if (devFallosApertura >= 3) {
      devFallosApertura = 0;
      devBloqueoHasta = ahora + 600000UL;   // 10 minutos
      return "{\"ok\":false,\"error\":\"bloqueado\"}";
    }
    return "{\"ok\":false,\"error\":\"letra_incorrecta\"}";
  }
  devFallosApertura = 0;

  if (estadoContacto || estadoArrancando || iTagActive)
    return "{\"ok\":false,\"error\":\"moto_en_uso\"}";

  if (devWindowActive)
    return "{\"ok\":true,\"accion\":\"dev_abierto\"}";

  if (ahora < devEnfriamientoHasta)
    return "{\"ok\":false,\"error\":\"espera\"}";

  uint32_t libre = ESP.getFreeHeap();
  if (libre < DEV_MIN_HEAP)
    return "{\"ok\":false,\"error\":\"memoria_insuficiente\",\"libre\":" + String(libre) + "}";

  devOpenRequested = true;
  return "{\"ok\":true,\"accion\":\"dev_abriendo\",\"segundos\":" + String(DEV_VENTANA_MS / 1000) + "}";
}

void procesarModoDev(unsigned long ahora) {
  if (devOpenRequested) {
    devOpenRequested = false;
    if (!devWindowActive) devAbrirVentana();
    return;
  }

  if (devRebootAt != 0) {
    if ((long)(ahora - devRebootAt) >= 0) {
      if (estadoContacto || estadoArrancando || iTagActive) {
        devRebootAt = 0;
        Serial.println("[PROG] ⚠️ Moto en uso: reinicio cancelado (los datos se aplican en el próximo encendido)");
      } else {
        Serial.println("[PROG] 🔄 Reiniciando para aplicar los datos nuevos...");
        delay(100);
        ESP.restart();
      }
    }
    return;
  }

  if (!devWindowActive) return;

  if (estadoContacto || estadoArrancando || iTagActive) {
    devCerrarVentana("moto en uso");
    return;
  }
  if ((long)(ahora - devWindowEnd) >= 0) {
    devCerrarVentana("tiempo agotado");
    return;
  }
  if (devNonceValido && (ahora - devNonceTime > DEV_RETO_VIDA_MS)) devNonceValido = false;

  if (!devRxPendiente) return;
  PaqueteDev p = devRx;
  devRxPendiente = false;

  if (p.len == 3 && p.data[0] == DEV_MSG_HELLO && p.data[1] == 'T' && p.data[2] == 'X') {
    if (ahora - devUltimoHello < 500) return;
    devUltimoHello = ahora;
    if (!devNonceValido) {
      esp_fill_random(devNonce, 12);
      devNonceTime = ahora;
      devNonceValido = true;
    }
    devAgregarPeer(p.mac);
    uint8_t out[13];
    out[0] = DEV_MSG_CHALLENGE;
    memcpy(out + 1, devNonce, 12);
    esp_now_send(p.mac, out, sizeof(out));
    Serial.println("[PROG] HELLO recibido, reto enviado");
    return;
  }

  if (p.len >= 32 && p.data[0] == DEV_MSG_CONFIG) {
    if (!devNonceValido) return;

    const uint8_t *iv = p.data + 1;
    int ctLen = p.len - 1 - 12 - 16;
    if (ctLen < 8 || ctLen > 80) {
      devNonceValido = false;
      devRegistrarFallo();
      return;
    }
    const uint8_t *ct  = p.data + 13;
    const uint8_t *tag = p.data + 13 + ctLen;

    uint8_t pt[80];
    bool ok = gcmAbrir(devKey, iv, devNonce, 12, ct, ctLen, tag, pt);
    devNonceValido = false;
    if (!ok) {
      Serial.println("[PROG] ❌ Mensaje NO auténtico (datos actuales o frase secreta no coinciden), descartado");
      devRegistrarFallo();
      return;
    }

    String txt = "";
    for (int i = 0; i < ctLen; i++) txt += (char)pt[i];
    int s1 = txt.indexOf('|');
    int s2 = (s1 >= 0) ? txt.indexOf('|', s1 + 1) : -1;
    int s3 = (s2 >= 0) ? txt.indexOf('|', s2 + 1) : -1;
    int s4 = (s3 >= 0) ? txt.indexOf('|', s3 + 1) : -1;
    bool formatoOk = (s1 > 0 && s2 > s1 && s3 > s2 && s4 > s3 && txt.indexOf('|', s4 + 1) < 0);

    String nuevoNombre = "";
    String nuevoPin = "";
    String nuevaMac = "";
    String nuevaLetra = "";
    String nuevaMac2 = "";
    if (formatoOk) {
      nuevoNombre = txt.substring(0, s1);
      nuevoPin    = txt.substring(s1 + 1, s2);
      nuevaMac    = txt.substring(s2 + 1, s3);
      nuevaLetra  = txt.substring(s3 + 1, s4);
      nuevaMac2   = txt.substring(s4 + 1);
      nuevaMac.toLowerCase();
      nuevaMac2.toLowerCase();
      nuevaLetra.toUpperCase();
      formatoOk = nombreValido(nuevoNombre) && pinValido(nuevoPin) && macValida(nuevaMac) &&
                  nuevaLetra.length() == 1 && letraValida(nuevaLetra[0]) &&
                  (nuevaMac2.length() == 0 || (macValida(nuevaMac2) && nuevaMac2 != nuevaMac));
    }

    uint8_t estado = 1;
    if (formatoOk) {
      Preferences pr;
      pr.begin("tharix", false);
      pr.putString("btname", nuevoNombre);
      pr.putString("pin", nuevoPin);
      pr.putString("itag", nuevaMac);
      pr.putString("itag2", nuevaMac2);
      pr.putString("letra", nuevaLetra);
      pr.end();
      estado = 0;
      Serial.printf("[PROG] ✅ Datos guardados. Nombre: %s | PIN de %d caracteres | iTag 1: %s | iTag 2: %s | letra: %s\n",
                    nuevoNombre.c_str(), (int)nuevoPin.length(), nuevaMac.c_str(),
                    nuevaMac2.length() ? nuevaMac2.c_str() : "(ninguno)", nuevaLetra.c_str());
    } else {
      Serial.println("[PROG] ⚠️ Datos con formato inválido, no se guardó nada");
    }

    uint8_t iv2[12];
    esp_fill_random(iv2, 12);
    uint8_t ct2[1];
    uint8_t tag2[16];
    gcmSellar(devKey, iv2, devNonce, 12, &estado, 1, ct2, tag2);
    uint8_t ack[30];
    ack[0] = DEV_MSG_ACK;
    memcpy(ack + 1, iv2, 12);
    ack[13] = ct2[0];
    memcpy(ack + 14, tag2, 16);
    devAgregarPeer(p.mac);
    esp_now_send(p.mac, ack, sizeof(ack));

    if (estado == 0) devRebootAt = ahora + 800;
    else devRegistrarFallo();
    return;
  }
}

// ============================================================
//  SETUP
// ============================================================
void setup() {
  // SOLUCIÓN ANTI-GLITCH: BLOQUEO INMEDIATO DE RELÉS
  digitalWrite(PIN_CONTACTO, HIGH);
  digitalWrite(PIN_ARRANQUE, HIGH);

  pinMode(PIN_CONTACTO, OUTPUT);
  pinMode(PIN_ARRANQUE, OUTPUT);

  digitalWrite(PIN_CONTACTO, HIGH);
  digitalWrite(PIN_ARRANQUE, HIGH);

  setup_app();

  Serial.println("\n🚀 Iniciando THARIX Dual (Android BT Classic + iOS BLE GATT + iTag)");
  Serial.println("================================================================");
  Serial.print("🎯 iTag 1: ");
  Serial.println(cfgItagMac);
  Serial.print("🎯 iTag 2: ");
  Serial.println(cfgItagMac2.length() ? cfgItagMac2 : String("(ninguno)"));
  Serial.printf("📱 Dispositivo: %s (PIN: %s)\n", cfgBtName.c_str(), cfgPin.c_str());
  Serial.println("✅ Android: Bluetooth Classic SPP | iOS: BLE GATT Server");
  Serial.println("✅ Modos: EXCLUYENTES - App (Android/iOS) O iTag");
  Serial.printf("🛠️ [PROG] Letra activa: %c | Memoria libre pre-BLE: %u bytes\n",
                cfgLetra, (unsigned)ESP.getFreeHeap());

  digitalWrite(PIN_LED, LOW);

  initializeBLE();

  Serial.printf("🧠 Memoria libre post-BLE: %u bytes\n", (unsigned)ESP.getFreeHeap());

  lastActivityTime = millis();
  for (int i = 0; i < 2; i++) {
    iTags[i].lastPingResponseTime = millis();
  }

  Serial.println("📡 Iniciando primer escaneo BLE (iTag)...");
  startBLEScan();

  xTaskCreatePinnedToCore(tareaApp, "TareaApp", 12288, NULL, 1, &TareaAppHandle, 0);
  Serial.println("[RTOS] TareaApp asignada al Nucleo 0 ✅");
  Serial.println("================================================================");
  Serial.println("✅ Sistema listo - Esperando conexión Android, iOS o iTag...");
}

// ============================================================
//  LOOP PRINCIPAL (Núcleo 1: iTag BLE + Modo Programación)
// ============================================================
void loop() {
  unsigned long currentTime = millis();

  procesarModoDev(currentTime);

  for (int i = 0; i < 2; i++) {
    if (pendingCleanup[i]) {
      pendingCleanup[i] = false;
      forceDisconnect(i);
    }
  }

  processAutoStart(currentTime);

  if (!appActive && linkLostTime != 0 && !isAnyConnected &&
      currentTime - linkLostTime >= CONTACT_GRACE_MS) {
    linkLostTime = 0;
    Serial.println("⏱️ [iTag] Gracia agotada - cortando contacto");
    cortarContactoITag();
  }

  if (!appActive) {
    forceDisconnectIfTagOff();
    verifyRealConnection(currentTime);

    for (int i = 0; i < 2; i++) {
      if (iTags[i].isConnected &&
          currentTime - iTags[i].lastPingTime > PING_INTERVAL) {
        iTags[i].lastPingTime = currentTime;
        performGATTPing(i);
      }
    }
  }

  switch (currentState) {
    case STATE_DISCONNECTED:
      handleDisconnectedState(currentTime);
      break;

    case STATE_SCANNING:
      handleScanningState(currentTime);
      break;

    case STATE_DEVICE_FOUND:
      handleDeviceFoundState();
      break;

    case STATE_CONNECTING:
      handleConnectingState(currentTime);
      break;

    case STATE_CONNECTED:
      handleConnectedState(currentTime);
      break;

    case STATE_ERROR:
      handleErrorState(currentTime);
      break;
  }

  checkSystemStability();
  delay(10);
}
