# Plan de migración a ESP32-S3-Touch-LCD-1.46

**Proyecto:** AxTarget Care · segunda generación de pulsera
**Base:** auditoría `01-auditoria.md` (commit `f33e42b`)
**Destino:** `firmware/esp32s3_axtarget_care/` (ESP-IDF 5.3+, LVGL 8.3, NimBLE)

---

## 1. Decisión de arquitectura

### 1.1 Framework: ESP-IDF 5.3 (no Arduino)

| Criterio | ESP-IDF | Arduino |
| --- | --- | --- |
| Control de pantalla QSPI y LVGL | Driver `esp_lcd` + ejemplo oficial de Waveshare | Envoltorio del mismo driver |
| Tareas y prioridades FreeRTOS | Control total (dos núcleos, *pinning*) | Limitado |
| BLE | NimBLE, GATT completo, multiconector | Bluedroid, más pesado |
| Audio | I²S estándar, AFE | Librerías externas |
| Tamaño y arranque | Particiones propias, PSRAM, OTA | Menos control |

El ejemplo oficial de la placa está escrito en ESP-IDF 5.4/5.5 y usa
`esp_lcd_spd2010` (Apache-2.0). Se adopta ESP-IDF porque el proyecto necesita
tareas independientes, audio continuo, BLE y pantalla a la vez.

**Nota de versión:** la documentación de Waveshare pide ESP-IDF ≥ 5.4.1 para
esta placa. El proyecto se ha compilado contra **5.3.2**, que compila sin
errores, pero la versión recomendada para producción es **5.4.1 o superior**;
el `README.md` del firmware lo indica.

### 1.2 Interfaz: LVGL 8.3 + panel SPD2010

Se usa LVGL 8.3 (la versión del ejemplo oficial), con dos buffers parciales de
1/10 de pantalla en PSRAM, `esp_lcd` en QSPI a 80 MHz y tarea de LVGL fijada al
núcleo 1. El táctil SPD2010 se lee por I²C (registros de 16 bits) y se inyecta
en LVGL como `lv_indev`.

### 1.3 Detección de voz: clasificador propio, no "palabra de activación"

ESP-SR (WakeNet/MultiNet) reconoce inglés y chino; sus comandos se definen con
fonemas y no cubre español de forma fiable. Por eso se implementa una cadena
propia:

```
I²S 16 kHz mono → VAD por energía → ventanas de 1.0 s con salto de 0.5 s
   → MFCC 13 coeficientes × 40 tramas → red MLP int8 (runtime propio en C)
   → votación 2 de 3 ventanas + umbral de confianza + tiempo refractario
```

- **Runtime:** inferencia int8 propia (~200 líneas), sin dependencias externas.
- **Modelo:** no se incluye entrenado. El firmware arranca en modo
  `VOICE_MODEL_ABSENT`: captura y calcula MFCC, pero **no** genera eventos de
  voz. El procedimiento reproducible (`tools/voice_model/`) entrena el modelo,
  lo evalúa y exporta `axt_voice_model.c/h`.
- **Clases:** `ayuda`, `auxilio`, `voz_normal`, `ruido`, `no_reconocido`.
- **No se afirma precisión:** no hay datos de validación todavía.

### 1.4 Comunicación

- **BLE (NimBLE):** se conserva el servicio `6b9f0001-…` con sus tres
  características para compatibilidad con la app actual, y se añade el
  servicio extendido `6b9f0010-…` con estado, eventos con fecha, configuración,
  hora y comandos. Detalle en `04-protocolo-ble.md`.
- **Wi-Fi:** estación (STA) con credenciales configuradas por BLE. Servidor
  HTTPS local compatible con el que ya consulta la app (`/health`,
  `/api/v1/sensor`, `/api/v1/stats`), con token Bearer y certificado
  autofirmado cuya huella SHA-256 se publica por BLE. Sin Internet para
  detectar; Internet solo si el teléfono lo necesita.

### 1.5 Organización del firmware

```
firmware/esp32s3_axtarget_care/
├── CMakeLists.txt
├── partitions.csv
├── sdkconfig.defaults
├── main/                     arranque y orquestación
└── components/
    ├── axt_board/            pines, I²C, TCA9554, batería, RTC, energía
    ├── axt_display/          panel SPD2010 + puerto LVGL
    ├── axt_touch/            táctil SPD2010 → lv_indev
    ├── axt_max30102/         driver + procesamiento de pulso/SpO₂
    ├── axt_motion/           driver QMI8658 (acc + giro)
    ├── axt_falldet/          detector de caídas (portable, con pruebas host)
    ├── axt_audio/            micrófono I²S y tonos/avisos por PCM5101
    ├── axt_voice/            VAD, MFCC, runtime y votación
    ├── axt_events/           gestor de eventos con fecha y cola
    ├── axt_storage/          NVS (ajustes) + registro persistente
    ├── axt_ble/              GATT legacy + extendido
    ├── axt_net/              Wi-Fi STA + HTTPS local
    └── axt_ui/               pantallas LVGL y tokens de diseño
```

### 1.6 Tareas y núcleos

| Tarea | Núcleo | Prioridad | Periodo |
| --- | --- | --- | --- |
| LVGL (pantalla/táctil) | 1 | 4 | 10 ms |
| Sensores (MAX30102 100 Hz + QMI 50 Hz) | 0 | 6 | 10 ms |
| Audio (I²S + VAD + MFCC) | 0 | 7 | continua (bloques de 20 ms) |
| Inferencia de voz | 0 | 5 | por ventana de 1 s |
| BLE | 0/1 | 5 | por evento |
| Wi-Fi/HTTPS | 1 | 3 | por petición |
| Energía/estado | 1 | 2 | 1 s |

El audio **no** espera a BLE ni a la pantalla: la captura y el análisis viven
en su propia tarea y solo publican resultados por cola.

---

## 2. Fases de trabajo

| Fase | Contenido | Verificación |
| --- | --- | --- |
| 0 | Auditoría | `01-auditoria.md` |
| 1 | Plan, matriz de equivalencias, diagrama | revisión documental |
| 2 | Esqueleto + placa (I²C, TCA9554, batería, energía) | `idf.py build` |
| 3 | Pantalla + táctil + LVGL | `idf.py build` |
| 4 | MAX30102 + QMI8658 + detector | `idf.py build` + pruebas host |
| 5 | Eventos, almacenamiento, BLE | `idf.py build` |
| 6 | Interfaz (6 pantallas) | `idf.py build` + capturas de maqueta |
| 7 | Audio + voz (runtime, VAD, MFCC) | `idf.py build` + pruebas host |
| 8 | Wi-Fi + HTTPS | `idf.py build` |
| 9 | Android: cliente nuevo, integración, pruebas | `testDebugUnitTest` |
| 10 | Documentación, matriz de pruebas, empaquetado | revisión final |

Después de cada fase se compila y se corrigen los errores antes de avanzar.

---

## 3. Riesgos técnicos y mitigación

| Riesgo | Probabilidad | Impacto | Mitigación |
| --- | --- | --- | --- |
| Umbrales de caída no calibrados para el QMI8658 real | Media | Alto | Misma escala (±8 g → 4096 LSB/g); calibración inicial y registro de eventos para ajuste; pruebas host con señales sintéticas |
| Ruido del micrófono integrado | Media | Medio | VAD con histéresis, MFCC normalizados, votación temporal; validación con audios reales |
| Modelo de voz sin datos | Alta | Medio | Modo seguro sin modelo; el sistema de caídas sigue operativo; entrenamiento reproducible documentado |
| Memoria PSRAM insuficiente para LVGL + audio | Baja | Alto | Buffers parciales, colas acotadas, PSRAM octal configurada |
| Conflictos en el bus I²C (táctil, RTC, IMU, MAX) | Media | Medio | Mutex único por bus, 400 kHz, acceso exclusivo por transacción |
| TLS local pesado | Media | Medio | Certificado autofirmado generado una vez y guardado; una conexión a la vez |
| BLE con el teléfono sin emparejar | Baja | Medio | Se conserva la política actual (solo dispositivos vinculados) |
| Deriva visual respecto a Figma | Media | Medio | Tokens de la app + logotipo; revisión con el archivo original antes de cerrar |
| Consumo alto por audio continuo | Media | Medio | Audio solo con monitoreo activo, VAD primero, *light sleep* entre bloques |

---

## 4. Compatibilidad y migración controlada

1. **BLE:** la app actual seguirá conectándose al servicio `6b9f0001-…`. Las
   características nuevas viven en otro servicio, así que un teléfono con la
   versión anterior sigue funcionando sin cambios.
2. **Android:** la app detecta qué servicio ofrece el dispositivo y usa el
   cliente adecuado (UNO Q o ESP32-S3). Se conservan el emparejamiento, el
   modo Wi-Fi y la huella del certificado.
3. **Supabase:** el ESP32-S3 se registra como dispositivo nuevo
   (`logical_id = esp32s3-axtarget-care`, `device_type = wearable`). No se
   modifica el esquema: los tipos permitidos ya incluyen `wearable`.
4. **UNO Q:** no se toca ni se elimina. Su documentación se marca como
   "hardware anterior".
5. **Datos:** los eventos nuevos (`fall_confirmed`, `voice_help_detected`,
   `manual_help`) se mapean a las categorías que la app ya sincroniza.

---

## 5. Criterios de aceptación

- El firmware compila sin errores para `esp32s3` y produce un binario con las
  particiones correctas.
- Las pruebas host del detector de caídas y de la cadena de voz pasan.
- El servicio BLE legacy expone los mismos UUID y formatos que el UNO Q.
- El servicio extendido entrega eventos con fecha, estado y batería.
- La app compila y sus pruebas unitarias siguen pasando.
- Cada prueba de la matriz indica si se ejecutó en hardware, en simulación o
  solo se diseñó.
