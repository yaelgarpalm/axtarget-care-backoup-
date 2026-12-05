# Protocolo BLE de AxTarget Care en ESP32-S3

Este documento describe el contrato binario que implementa
`firmware/esp32s3_axtarget_care/components/axt_ble` y que consume la app Android
(`BleProtocol.kt`, `Esp32S3BleClient.kt`). Todos los UUID, offsets y tamaños
provienen del código; ninguna cifra es estimada.

## 1. Principios de diseño

1. **Compatibilidad heredada.** El servicio `6b9f0001…` con pulso, SpO₂ y
   contador de caídas es idéntico al del UNO Q. La app existente puede seguir
   conectándose sin cambios; el ESP32-S3 también aparece en el escaneo que filtra
   por ese servicio.
2. **Extensión aditiva.** Todo lo nuevo vive en el servicio `6b9f0010…`. Un
   teléfono que no lo conozca ignora esas características.
3. **Datos binarios little-endian**, sin texto excepto en las dos características
   JSON (`INFO` y `NET`), para que el costo por notificación sea mínimo.
4. **Escrituras cifradas.** Todas las escrituras exigen enlace cifrado (bonding
   sin MITM). Las lecturas sensibles (`INFO`, `NET`) también.

## 2. Anuncio y conexión

| Parámetro | Valor |
|---|---|
| Nombre (scan response) | `AxTarget S3` |
| Servicio anunciado | `6b9f0001-6e2a-4f72-a11d-545a696e6461` |
| Modo de conexión | Undirected, discoverable general |
| Seguridad | `BLE_GATT_CHR_F_WRITE_ENC` / `READ_ENC`; sin MITM |
| MTU preferido | 185 bytes (NimBLE) |

El firmware inicia `ble_gap_security_initiate()` al conectar. La app solo acepta
dispositivos ya emparejados (`UnoQBlePolicy.mayConnect`) y verifica el nombre
anunciado antes de intentar conectar, para no interferir con un UNO Q cercano.

## 3. Servicio heredado `6b9f0001-6e2a-4f72-a11d-545a696e6461`

| UUID | Nombre | Propiedades | Formato |
|---|---|---|---|
| `6b9f0002-…` | Pulso | Read, Notify | `u16` bpm LE |
| `6b9f0003-…` | SpO₂ | Read, Notify | `u8` % |
| `6b9f0004-…` | Caídas | Read, Notify | `u32` contador acumulado LE |

Cada lectura de `VITALS` también actualiza las tres características heredadas,
de modo que un cliente antiguo ve datos coherentes.

## 4. Servicio extendido `6b9f0010-6e2a-4f72-a11d-545a696e6461`

| UUID | Nombre | Propiedades | Tamaño | Notas |
|---|---|---|---|---|
| `…0011` | STATUS | Read, Notify | 20 B | cada 1 s |
| `…0012` | VITALS | Read, Notify | 12 B | cada 2 s |
| `…0013` | EVENTS | Read, Notify | 16 B | al ocurrir un evento |
| `…0014` | ACK | Write (ENC) | 4 B | acuse del último evento |
| `…0015` | CONFIG | Read, Write (ENC) | 16 B | ajustes |
| `…0016` | TIME | Write (ENC) | 8 B | `u64` ms desde epoch |
| `…0017` | COMMAND | Write (ENC) | 1 B | comandos |
| `…0018` | INFO | Read (ENC) | texto | identificación |
| `…0019` | NET | Read/Write (ENC) | JSON / texto | red y token |

### 4.1 STATUS (20 bytes)

| Offset | Tipo | Campo |
|---|---|---|
| 0 | `u8` | versión mayor |
| 1 | `u8` | versión menor |
| 2 | `u8` | parche |
| 3 | `u8` | flags |
| 4 | `u8` | batería % |
| 5 | `u16` | batería mV |
| 7 | `u8` | estado del dispositivo |
| 8 | `u8` | calidad de señal óptica 0–100 |
| 9 | `u32` | uptime en segundos |
| 13 | `u32` | contador de caídas |
| 17–19 | — | reservado (cero) |

Flags (bit):

| Bit | Máscara | Significado |
|---|---|---|
| 0 | `0x01` | monitoreo activo |
| 1 | `0x02` | detección de caídas activa |
| 2 | `0x04` | detección de voz activa |
| 3 | `0x08` | MAX30102 presente |
| 4 | `0x10` | QMI8658 presente |
| 5 | `0x20` | cargando |
| 6 | `0x40` | enlace cifrado |
| 7 | `0x80` | modelo de voz cargado (no demo) |

Estados: `0` en espera, `1` vigilancia, `2` alerta de caída, `3` alerta de
ayuda, `4` error/revisar.

### 4.2 VITALS (12 bytes)

| Offset | Tipo | Campo |
|---|---|---|
| 0 | `u16` | bpm |
| 2 | `u8` | SpO₂ % |
| 3 | `u8` | calidad 0–100 |
| 4 | `u8` | flags |
| 5 | `u8` | reservado |
| 6 | `u32` | epoch en segundos (0 si no hay RTC) |
| 10–11 | — | reservado |

Flags: bit 0 dedo detectado, bit 1 lectura válida. Si no hay dedo, el firmware
envía ceros con el flag apagado; la app no inventa valores.

### 4.3 EVENTS (16 bytes)

| Offset | Tipo | Campo |
|---|---|---|
| 0 | `u8` | tipo |
| 1 | `u8` | flags (bit 0 = confirmado) |
| 2 | `u32` | id incremental |
| 6 | `u32` | epoch en segundos |
| 10 | `u16` | confianza 0–1000 |
| 12 | `u16` | pico de impacto en mg (caídas) |
| 14 | `u8` | rotación en grados (caídas) |
| 15 | `u8` | reservado |

Tipos: `1` caída, `2` ayuda por voz, `3` ayuda manual, `4` cancelación, `5`
aviso del sistema.

La característica es de solo lectura con notificación. Tras procesar el evento,
la app escribe el id en `ACK` (4 bytes LE). El firmware marca el evento como
confirmado y deja de reenviarlo al reconectar. Los eventos no confirmados se
republican al volver a leer `EVENTS`.

### 4.4 CONFIG (16 bytes)

| Offset | Tipo | Campo |
|---|---|---|
| 0 | `u8` | brillo 0–100 |
| 1 | `u8` | volumen 0–100 |
| 2 | `u8` | flags: bit 0 voz, bit 1 caídas |
| 3 | `u8` | umbral de voz % (50–95 útil) |
| 4 | `i16` | zona horaria en minutos (p. ej. −360) |
| 6–15 | — | reservado |

### 4.5 TIME y COMMAND

- `TIME`: 8 bytes `u64` LE con milisegundos desde epoch. El firmware lo divide
  entre 1000 y ajusta el RTC (PCF85063) y el desfase de zona horaria.
- `COMMAND`: 1 byte.

| Código | Comando | Efecto |
|---|---|---|
| 1 | Iniciar monitoreo | sensores y voz activos |
| 2 | Detener monitoreo | pausa sensores y voz |
| 3 | Cancelar alerta | cierra la cuenta regresiva |
| 4 | Borrar eventos | vacía el historial en NVS |
| 5 | Calibrar IMU | recalibra QMI8658 (200 muestras) |

### 4.6 INFO y NET

`INFO` devuelve `AxTarget Care ESP32-S3-Touch-LCD-1.46` (texto UTF-8).

`NET` publica:

```json
{"net":"<64 hex>","ip":"192.168.1.42","ap":false,"token":"<32 hex>"}
```

- `net`: huella SHA-256 del certificado HTTPS autofirmado.
- `ip`: dirección actual; `0.0.0.0` en modo AP.
- `ap`: `true` si el dispositivo está en punto de acceso abierto
  `AxTarget-Care`.
- `token`: Bearer de la API local (generado una vez y guardado en NVS).

Al escribir `NET` el texto debe ser `ssid\ncontraseña` (una sola línea de
separación, máximo 129 bytes). El firmware guarda las credenciales y **reinicia**
para aplicarlas, porque el arranque configura STA/AP antes de crear el servidor.

## 5. Flujo típico en la app

```
App                         ESP32-S3
 |  escaneo (servicio 6b9f0001, nombre "AxTarget S3")
 |------------------------------>
 |  connectGatt + discoverServices
 |------------------------------>
 |  setCharacteristicNotification + CCCD en BPM, SpO2, Caídas, STATUS, VITALS, EVENTS
 |------------------------------>
 |  read STATUS, VITALS, EVENTS, NET  (lecturas cifradas tras bonding)
 |------------------------------>
 |  write TIME (epoch ms)
 |------------------------------>
 |<--------- notify STATUS cada 1 s
 |<--------- notify VITALS cada 2 s
 |<--------- notify EVENTS al detectar caída o voz
 |  write ACK(id)
 |------------------------------>
```

1. Si `NET.ip` es válido y la huella tiene 64 hex, la app guarda
   `esp32s3_base_url`, `esp32s3_fingerprint` y el token cifrado
   (`Esp32S3LocalAuth`), y activa `esp32s3_prefer_poll`.
2. Con el modo de pulsera en Wi-Fi, el servicio de monitoreo empieza a sondear
   `https://<ip>:8081/api/v1/sensor` cada 5 s con *pinning* de huella. El UNO Q
   conserva su propia configuración guardada: solo se cambia la fuente cuando el
   ESP32-S3 está disponible.
3. Los eventos de caída o voz disparan la cuenta regresiva de 20 s existente
   (`beginCountdown(source = "esp32s3" | "esp32s3_voice")`), con las mismas
   opciones de cancelación, SMS y llamadas que el UNO Q.

## 6. Migración controlada en Android

| Aspecto | UNO Q (sin cambios) | ESP32-S3 |
|---|---|---|
| Cliente BLE | `UnoQBleClient` | `Esp32S3BleClient` |
| Activación | según `bracelet_connection_enabled` y modo BLE | solo tras pulsar «Conectar pulsera ESP32-S3» (`esp32s3_ble_enabled`) |
| Servicio | `6b9f0001…` | `6b9f0001…` + `6b9f0010…` |
| HTTPS | ajustes manuales en Ajustes | descubierto por BLE (`NET`) |
| Eventos | `persistArduinoSample` (contador) | `handleEsp32Event` con ACK |
| Token | `UnoQLocalAuth` | `Esp32S3LocalAuth` (alias de Keystore propio) |

Ningún flujo del UNO Q se elimina: si `esp32s3_ble_enabled` está en `false`
(valor por defecto), la app se comporta exactamente como antes de la migración.

## 7. Ejemplo de prueba manual con nRF Connect

1. Empareja `AxTarget S3` en Ajustes de Bluetooth (el bonding se completa al
   conectar desde nRF Connect si el sistema lo solicita).
2. Conecta y localiza el servicio `6b9f0010-6e2a-4f72-a11d-545a696e6461`.
3. Activa notificaciones en `0011`, `0012` y `0013`. Deberías ver un paquete de
   20 bytes cada segundo y uno de 12 bytes cada dos segundos.
4. Lee `0019` (NET): JSON con huella, IP y token. Compruébalo con:
   `openssl s_client -connect <ip>:8081 -showcerts | openssl x509 -fingerprint -sha256 -noout`.
5. Escribe en `0016` ocho bytes: `date +%s%3N` en hex little-endian (por ejemplo
   `ef be ad de 00 00 00 00`). El RTC del reloj debe actualizarse.
6. Escribe `03` en `0017` para cancelar una alerta activa.
7. Para probar un evento sin caída real, usa el botón «Solicitar ayuda» de la
   pantalla y observa `0013`; confirma con `0014` escribiendo el id recibido.

## 8. Errores y depuración

| Síntoma | Causa probable | Solución |
|---|---|---|
| Escritura devuelve `Insufficient Encryption` | falta bonding | empareja desde Ajustes y reconecta |
| No aparecen notificaciones | CCCD no escrito | revisa `enableNextNotification` en la app |
| `NET` devuelve `0.0.0.0` | sin Wi-Fi | configura credenciales o usa el AP |
| Eventos repetidos | ACK no enviado | la app debe escribir `0014` |
| La app no encuentra la pulsera | nombre anunciado distinto | comprueba `DEVICE_NAME` en `axt_ble.c` |

## 9. Compatibilidad de versiones

El byte 0–2 de `STATUS` es la versión del firmware. La app tolera versiones
nuevas siempre que los primeros campos mantengan el orden; si en el futuro se
añaden campos, se usarán los bytes reservados 17–19 de `STATUS` y 10–11 de
`VITALS` antes de cambiar tamaños.
