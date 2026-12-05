# Matriz de equivalencias: Arduino UNO Q → ESP32-S3-Touch-LCD-1.46

Cada función existente se migra a un módulo concreto. "Equivale a" indica el
archivo del firmware nuevo; "Estado" indica si está implementado en este
repositorio y cómo se verificó.

Leyenda de estado: **Implementado** (código + compilación), **Implementado +
prueba host** (además pasa pruebas en PC), **Pendiente de hardware** (código
listo, requiere placa para validar).

## 1. Hardware y adquisición

| Función actual (UNO Q) | Implementación actual | Equivale a (ESP32-S3) | Cambio técnico | Estado |
| --- | --- | --- | --- | --- |
| I²C por software 25 kHz, bus MAX en D7/D6 | `sketch.ino` líneas 138–285 | `axt_board/axt_i2c.c` | Bus hardware 400 kHz, mutex único, recuperación por *clock pulses* | Implementado |
| I²C por software 25 kHz, bus MPU en D3/D2 | `sketch.ino` líneas 145–148 | Eliminado | El QMI8658 comparte el bus integrado (GPIO10/11) | — |
| MAX30102 en `0x57`, Part ID `0x15` | `maxBegin()` | `axt_max30102/axt_max30102.c` | Driver I²C ESP-IDF; misma secuencia de registros y verificación de ID | Implementado |
| FIFO con promedio ×4, 400 sps, 18 bits | `FIFO_CFG`, `SPO2_CFG`, `maxPoll()` | `axt_max30102.c` (`axt_max30102_poll`) | Igual; lectura de hasta 8 muestras por transacción | Implementado |
| Detección de dedo por histéresis | `processSample()` | `axt_max30102.c` | Mismos umbrales (`FINGER_ON/OFF`) | Implementado |
| Filtro de pulso + mediana de IBI | `processSample()`, `addIbi()` | `axt_max30102.c` | Mismo algoritmo, en coma flotante | Implementado |
| SpO₂ por razón de razones, 3 ventanas | `processSample()` | `axt_max30102.c` | Mismas constantes `SPO2_A/B`, PI 0.05–20 % | Implementado |
| Códigos de error de bus/sensor | `errText()` | `axt_max30102.h` (`AXT_MAX_ERR_*`) | Se conservan y se publican por BLE | Implementado |
| Reintento cada 2 s tras fallo | `loop()` | `axt_max30102.c` | Igual | Implementado |
| MPU6050 `0x68`, ±8 g, 4096 LSB/g, 50 Hz | `mpuBegin()`, `mpuPoll()` | `axt_motion/axt_qmi8658.c` | QMI8658 `0x6B`, ±8 g, 4096 LSB/g, ODR 62.5 Hz, LPF | Pendiente de hardware |
| Pico de aceleración expuesto | `g_magMaxMg`, `g_picoLeido` | `axt_falldet` (pico por evento) | El evento lleva el pico; ya no hace falta el "leído/no leído" | Implementado |

## 2. Detección de caídas

| Función actual | Implementación actual | Equivale a | Cambio | Estado |
| --- | --- | --- | --- | --- |
| Máquina de estados NORMAL/LIBRE/ASENTANDO/OBSERVANDO | `caida.h` | `axt_falldet/axt_falldet.c` | Port a C, mismos estados y umbrales | Implementado + prueba host |
| Caída libre < 0.5 g, 2 muestras | `CAIDA_LIBRE_MG`, `CAIDA_LIBRE_MIN` | `axt_falldet.h` | Idéntico | Implementado + prueba host |
| Impacto > 2.5 g en 1 s | `CAIDA_IMPACTO_MG`, `CAIDA_VENTANA_MS` | idem | Idéntico | Implementado + prueba host |
| Asentamiento 1 s | `CAIDA_ASENTAR_MS` | idem | Idéntico | Implementado + prueba host |
| Quietud 2 s, rango < 300 mg | `CAIDA_QUIETO_MS`, `CAIDA_QUIETO_RANGO_MG` | idem | Idéntico | Implementado + prueba host |
| Cambio de postura ≥ 35° | `CAIDA_GIRO_MIN_DEG` | idem | Idéntico | Implementado + prueba host |
| Veredicto con motivo | `CaidaResultado` | `axt_fall_result_t` | Idéntico | Implementado + prueba host |
| Aviso visual 3 s | `CAIDA_AVISO_MS` | Pantalla E + `axt_events` | El aviso dura hasta que el usuario cancela o expira | Implementado |
| Calibración inicial | No existía | `axt_qmi8658_calibrate()` | Nuevo: offset de giro y comprobación de gravedad | Pendiente de hardware |
| Filtrado de ruido | DLPF del MPU | LPF del QMI8658 + media móvil de 3 | Nuevo | Pendiente de hardware |
| Registro de eventos | Solo contador en RAM | `axt_events` + `axt_storage` | Eventos con fecha, tipo, pico y giro | Implementado |

## 3. Alertas y eventos

| Función actual | Implementación actual | Equivale a | Cambio | Estado |
| --- | --- | --- | --- | --- |
| Aviso de caída al teléfono | Contador `caidas` | BLE legacy `caidas` + evento extendido | Se conserva el contador y se añade evento con fecha | Implementado |
| Activación de alerta en la app | `GuardianMonitorService` (delta de contador) | Igual + evento extendido | La app nueva usa el evento; la anterior sigue con el contador | Implementado |
| Cancelación de falsa alarma | Solo desde el teléfono | Pantalla E (táctil) + BLE | Nueva cancelación local | Implementado |
| Solicitud de ayuda manual | Solo desde la app | Pantalla D + evento `manual_help` | Nueva | Implementado |
| Solicitud de ayuda por voz | No existía | `axt_voice` + evento `voice_help_detected` | Nueva; requiere modelo entrenado | Implementado (runtime) / modelo pendiente |
| Señal acústica | No existía | `axt_audio` (tonos por PCM5101) | Nueva | Pendiente de hardware |
| Fecha y hora del evento | Hora del teléfono | RTC PCF85063 + hora del teléfono por BLE | Nueva | Pendiente de hardware |

## 4. Interfaz

| Función actual | Implementación actual | Equivale a | Cambio | Estado |
| --- | --- | --- | --- | --- |
| Pantalla | Ninguna | `axt_ui` (6 pantallas LVGL) | Nueva | Implementado |
| Táctil | Ninguno | `axt_touch` (SPD2010) | Nueva | Pendiente de hardware |
| Brillo | Ninguno | `axt_board` (LEDC GPIO5) | Nueva | Pendiente de hardware |
| Logotipo e identidad | Solo en Android | `axt_ui_theme.c` + `assets/logo.c` | Nueva | Implementado |

## 5. Comunicaciones

| Función actual | Implementación actual | Equivale a | Cambio | Estado |
| --- | --- | --- | --- | --- |
| Servicio BLE `6b9f0001-…` | BlueZ/D-Bus | `axt_ble` (NimBLE) | Mismos UUID y formatos | Implementado |
| Pulso `uint16` LE | `server.py` | idem | Igual | Implementado |
| SpO₂ `uint8` | idem | idem | Igual | Implementado |
| Caídas `uint32` LE | idem | idem | Igual | Implementado |
| Emparejamiento obligatorio | `UnoQBlePolicy` (app) | `axt_ble` (`BLE_GAP_EVENT_ENC_CHANGE`) | El firmware exige enlace cifrado | Implementado |
| Servicio extendido | No existía | `axt_ble` (servicio `6b9f0010-…`) | Nuevo | Implementado |
| HTTPS local con token | `main.py` + `api_tls.py` | `axt_net` | Mismos endpoints, token Bearer, certificado autofirmado | Pendiente de hardware |
| Huella SHA-256 fijada | `ArduinoHttps` | `axt_net` (la publica por BLE) | Igual modelo de confianza | Pendiente de hardware |
| SQLite local | `main.py` | `axt_storage` (registro en flash) | Nuevo formato, misma función | Implementado |

## 6. Aplicación Android

| Función actual | Implementación actual | Equivale a | Cambio | Estado |
| --- | --- | --- | --- | --- |
| Cliente BLE del UNO Q | `UnoQBleClient.kt` | Se conserva | Sin cambios | Intacto |
| Cliente BLE ESP32-S3 | No existía | `Esp32S3BleClient.kt` | Nuevo, detecta el servicio extendido | Implementado |
| Parseo del protocolo | Dentro del cliente | `BleProtocol.kt` | Nuevo, con pruebas unitarias | Implementado + prueba |
| Eventos de caída | Delta de contador | Evento con fecha + contador | Sin perder el camino anterior | Implementado |
| Evento de voz | No existía | `voice_help_detected` → flujo de ayuda | Nuevo | Implementado |
| Estado del dispositivo | Solo texto | Estado + batería + sensores | Nuevo | Implementado |
| Registro en Supabase | `arduino-uno-q` | `esp32s3-axtarget-care` (`wearable`) | Dispositivo nuevo, sin migración de esquema | Implementado |

## 7. Diferencias que no se migran (y por qué)

| Elemento del UNO Q | Motivo |
| --- | --- |
| Arduino Bridge | No existe en ESP-IDF; el firmware accede a los sensores directamente. |
| Contenedores Docker y Brick BLE | Sustituidos por NimBLE dentro del firmware. |
| Servidor Python y SQLite | Sustituidos por tareas C y almacenamiento en flash. |
| I²C por software | El ESP32-S3 tiene dos controladores I²C; se usa hardware. |
| Segundo bus I²C para el MPU | El QMI8658 está cableado al bus integrado. |
| `g_picoLeido` | El evento de caída ya lleva el pico; no hay consulta a 1 Hz. |
