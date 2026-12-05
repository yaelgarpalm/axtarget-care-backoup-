# Instalación y configuración del firmware ESP32-S3

Esta guía describe cómo compilar, flashear y configurar
`firmware/esp32s3_axtarget_care` en la placa **Waveshare ESP32-S3-Touch-LCD-1.46**
(ESP32-S3R8, 16 MB de flash, 8 MB de PSRAM octal, pantalla redonda de 412×412).

## 1. Requisitos

| Elemento | Versión probada | Notas |
|---|---|---|
| ESP-IDF | v5.3.2 | `git clone -b v5.3.2 --recursive https://github.com/espressif/esp-idf.git` |
| Python | 3.10–3.12 | el entorno virtual de IDF |
| CMake / Ninja | incluidos en IDF | |
| Cable USB-C de datos | — | el puerto USB de la placa |
| Drivers USB (Windows) | CH343/CP210x según lote | Linux/macOS no requieren |

Dependencias descargadas por el *component manager*: LVGL 8.3.x y `espressif/mdns`
(declaradas en `idf_component.yml`). La primera compilación necesita Internet.

## 2. Compilación

```bash
cd firmware/esp32s3_axtarget_care
. $HOME/esp-idf/export.sh        # o el . ./export.sh de tu instalación
idf.py set-target esp32s3        # solo la primera vez
idf.py build
```

La compilación genera:

| Archivo | Offset | Contenido |
|---|---|---|
| `build/bootloader/bootloader.bin` | `0x0` | bootloader |
| `build/partition_table/partition-table.bin` | `0x8000` | tabla de particiones |
| `build/axtarget_care_esp32s3.bin` | `0x10000` | aplicación |
| `build/storage.bin` | `0x410000` | SPIFFS con `voice_model.bin` si existe |

Si `data/voice_model.bin` no existe, la imagen contiene solo el `README.md` y el
firmware usa el modelo de demostración.

## 3. Flasheo

```bash
idf.py -p /dev/ttyACM0 flash monitor
```

En Windows el puerto suele ser `COM4` o similar. Si el flasheo falla:

1. Mantén pulsado **BOOT**, pulsa **RESET** y suelta **BOOT** (modo descarga).
2. Comprueba el cable (muchos cables USB-C solo alimentan).
3. Baja la velocidad: `idf.py -p COM4 -b 115200 flash`.

Para borrar NVS, SPIFFS y el token: `idf.py erase-flash` y vuelve a flashear.

## 4. Primer arranque

1. La pantalla muestra el logo AxTarget Care y la pantalla principal.
2. El dispositivo se anuncia por BLE como **AxTarget S3**.
3. Sin credenciales Wi-Fi, crea el AP abierto **AxTarget-Care**
   (`192.168.4.1`) y publica por BLE `{"net":…,"ip":"192.168.4.1","ap":true,…}`.
4. La app Android puede conectarse por BLE en cualquier caso: los datos
   biométricos y los eventos no dependen de Wi-Fi ni de Internet.

## 5. Configuración Wi-Fi

### 5.1 Desde la app Android (recomendado)

1. Empareja `AxTarget S3` en Ajustes → Bluetooth del teléfono.
2. En AxTarget Care, Ajustes → tarjeta **Pulsera ESP32-S3** → «Conectar pulsera
   ESP32-S3». La app detecta el servicio extendido y lee `NET`.
3. Con `ap = true`, envía credenciales (característica `NET`,
   `ssid\ncontraseña`). El dispositivo las guarda en NVS y **se reinicia**.
4. Tras el reinicio se conecta a la red, publica su IP y huella, y la app
   empieza a sondear `https://<ip>:8081/api/v1/sensor` con *pinning*.

### 5.2 Desde nRF Connect

Escribe en `6b9f0019-6e2a-4f72-a11d-545a696e6461` el texto UTF-8
`MiRed\nMiContraseña` (requiere enlace cifrado). Reinicia la placa (botón RESET).

### 5.3 Volver al modo AP

Borra la NVS (`idf.py erase-flash`) o envía credenciales vacías; el firmware
arranca en AP cuando `wifi_ssid` está vacío.

## 6. Verificación del servicio HTTPS

```bash
# Desde un equipo en la misma red (-k porque el certificado es autofirmado;
# la app Android sí hace pinning estricto de la huella)
curl -k https://192.168.1.42:8081/health
curl -k -H "Authorization: Bearer $TOKEN" https://192.168.1.42:8081/api/v1/sensor
```

`$TOKEN` es el valor que publica `NET` por BLE cifrado (el log solo indica su
longitud). La forma fiable de comprobar la huella es compararla con la que
publica `NET`:

```bash
openssl s_client -connect 192.168.1.42:8081 -showcerts </dev/null 2>/dev/null \
  | openssl x509 -fingerprint -sha256 -noout
```

Rutas disponibles:

| Ruta | Método | Auth | Descripción |
|---|---|---|---|
| `/` | GET | no | página informativa |
| `/health` | GET | no | estado, uptime, versión |
| `/api/v1/sensor` | GET | Bearer | última lectura (bpm, SpO₂, caídas, calidad) |
| `/api/v1/sensor` | POST | Bearer | registra una lectura externa (la cuenta `/stats`) |
| `/api/v1/stats` | GET | Bearer | contadores de lecturas publicadas |

El token se genera en el primer arranque (32 hex) y se guarda en NVS; se publica
solo por BLE cifrado. Para rotarlo: `idf.py erase-flash` (se pierde también la
configuración Wi-Fi y los eventos).

mDNS: `https://axtarget-care.local:8081` cuando la red lo admite.

## 7. Uso de la pantalla táctil

| Pantalla | Acciones |
|---|---|
| Principal | pulso, SpO₂, batería, estado de protección; accesos a Salud, Ayuda, Protección y Configuración |
| Salud | lectura actual, calidad de señal, aviso si no hay dedo |
| Protección | activar/desactivar caídas, contador, últimos eventos, calibrar IMU |
| Solicitar ayuda | botón grande de ayuda y volver |
| Alerta | «¿Estás bien?», cuenta regresiva de 20 s, «Estoy bien» y «Enviar alerta ahora» |
| Configuración | brillo, volumen, voz on/off, umbral de voz, zona horaria |

Los cambios se guardan en NVS y se reflejan en `CONFIG` por BLE.

## 8. Calibración del QMI8658

1. Coloca la pulsera sobre una mesa plana y sin vibración.
2. Protección → «Calibrar giroscopio» (o comando BLE `5`).
3. El firmware toma 200 muestras y calcula el sesgo; el resultado se usa en la
   detección de caídas y se informa por el log.

Repite la calibración si cambias la orientación de montaje de la placa.

## 9. Actualización del modelo de voz

Ver `06-modelo-voz.md`. Resumen: genera `model.bin`, cópialo a
`firmware/esp32s3_axtarget_care/data/voice_model.bin`, recompila y flashea; la
partición SPIFFS se regenera automáticamente.

## 10. Problemas frecuentes

| Síntoma | Causa | Solución |
|---|---|---|
| Pantalla negra, log normal | brillo a 0 | Configuración → brillo |
| Reinicio en bucle | PSRAM octal mal configurada | verifica `CONFIG_SPIRAM_MODE_OCT=y` |
| `BLE host init` falla | falta `CONFIG_BT_NIMBLE_NVS_PERSIST=y` | revisa `sdkconfig.defaults` |
| No conecta a Wi-Fi | SSID 5 GHz o WPA3 | usa 2.4 GHz / WPA2 |
| `curl` rechaza el certificado | huella distinta | vuelve a leer `NET` |
| La app no ve la pulsera | no está emparejada | empareja y reintenta |
| Voz nunca detecta | umbral alto o modelo demo | baja el umbral, revisa el log |

## 11. Compilación reproducible en CI

```bash
idf.py build
cd test/host && make test
```

Las pruebas de host no requieren hardware y validan el detector de caídas, el
protocolo y el pipeline de voz (MFCC + votación).
