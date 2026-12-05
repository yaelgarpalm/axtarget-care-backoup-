# Matriz de pruebas de la migración a ESP32-S3

Este documento separa con claridad **qué se ha probado y cómo**:

- **Unidad host (C)**: pruebas nativas en el equipo, sin hardware
  (`test/host`, `make test`).
- **Unidad JVM (Android)**: `./gradlew :app:testDebugUnitTest`.
- **Compilación**: `idf.py build` y `:app:assembleDebug`.
- **Simulación**: modelos/paquetes generados y decodificados fuera del chip.
- **Hardware físico**: requiere la placa y una persona; **no se ha ejecutado**
  en este entorno (no hay ESP32-S3 conectada).

## 1. Resumen de resultados

| Bloque | Pruebas | Resultado |
|---|---|---|
| Detección de caídas (C, host) | 15 comprobaciones | ✅ 0 fallos |
| Pipeline de voz (C, host) | 19 comprobaciones | ✅ 0 fallos |
| Protocolo BLE (C, host) | 19 comprobaciones | ✅ 0 fallos |
| Protocolo BLE (Kotlin) | 8 pruebas | ✅ pasan |
| Pruebas Android totales | 142 pruebas | ⚠️ 139 pasan, 3 fallos **preexistentes** (ver §6) |
| Firmware completo | `idf.py build` | ✅ bin 1 679 392 B + `storage.bin` 1 MB |
| App Android completa | `:app:assembleDebug` | ✅ APK generado |

## 2. Detección de caídas (`test/host/test_falldet.c`)

| ID | Función | Escenario sintético | Qué comprueba | Resultado |
|---|---|---|---|---|
| FD-01 | `test_fall_confirmed` | caída libre 60 ms → impacto 3,4 g → 3,2 s tendido → giro 90° | 1 evento, pico ≥ 3400 mg, giro > 80° | ✅ |
| FD-02 | `test_drop_on_table` | dejar la placa en la mesa (misma postura) | sin caída, descarte por postura | ✅ |
| FD-03 | `test_impact_with_movement` | golpe + oscilación ±900 mg | sin caída, descarte por movimiento | ✅ |
| FD-04 | `test_walking` | caminata de 20 s a 50 Hz | 0 caídas | ✅ |
| FD-05 | `test_jump_without_impact` | salto sin impacto | sin caída y detector en reposo | ✅ |
| FD-06 | `test_gyro_rejects_rotation` | giro continuo 120–250 dps | sin caída, descarte por movimiento | ✅ |
| FD-07 | `test_reset` | caída libre + `axt_fall_reset` | estado limpio, sin eventos pendientes | ✅ |

Parámetros por defecto (`axt_fall_default_config`): caída libre < 500 mg durante
2 muestras, impacto > 2500 mg en ≤ 1 s, asentamiento 1 s, quietud 2 s con rango
≤ 300 mg, giro ≥ 35°, giro medio en quietud ≤ 20 dps.

## 3. Voz (`test/host/test_voice.c`)

| ID | Función | Qué comprueba | Resultado |
|---|---|---|---|
| VO-01 | `test_mfcc_silence` | MFCC de silencio finito y plano tras CMN | ✅ |
| VO-02 | `test_mfcc_tone` | MFCC determinista y con energía para un tono | ✅ |
| VO-03 | `test_model` | parseo de cabecera, dimensiones y forward 2-2-2 | ✅ |
| VO-04 | `test_model` | rechazo de magic inválido y blob corto | ✅ |
| VO-05 | `test_model` | softmax normalizado (suma 1 ± 1e-4) | ✅ |
| VO-06 | `test_vote` | 1 ventana no alcanza; 2 de 3 confirman | ✅ |
| VO-07 | `test_vote` | voz normal o confianza bajo umbral no votan | ✅ |
| VO-08 | `test_vote` | ventanas no consecutivas también votan | ✅ |

Las 19 comprobaciones cubren MFCC, modelo y votación. La carga desde SPIFFS y la
caída al modelo demo se validan al compilar y en el arranque real (HW-18).

## 4. Protocolo BLE

### 4.1 C (`test/host/test_ble_proto.c`)

| ID | Función | Qué comprueba | Resultado |
|---|---|---|---|
| BL-01 | `test_status` | cabecera, batería LE, reservado y ida y vuelta | ✅ |
| BL-02 | `test_vitals` | pulso LE, SpO₂/calidad y epoch u32 en offset 6 | ✅ |
| BL-03 | `test_event` | id LE en offset 2, confianza, pico y giro | ✅ |
| BL-04 | `test_config` | brillo/volumen/flags y zona horaria negativa LE | ✅ |
| BL-05 | `test_ack_time` | ACK 4 B, rechazo corto y TIME u64 | ✅ |

### 4.2 Kotlin (`BleProtocolTest.kt`)

| ID | Caso | Resultado |
|---|---|---|
| KT-01 | STATUS con batería, uptime y caídas | ✅ |
| KT-02 | Paquetes cortos → `null` | ✅ |
| KT-03 | VITALS con dedo, válida y epoch | ✅ |
| KT-04 | EVENT de voz con confianza | ✅ |
| KT-05 | CONFIG de 16 B con zona −360 | ✅ |
| KT-06 | ACK y TIME little-endian | ✅ |
| KT-07 | Credenciales `ssid\nclave` | ✅ |
| KT-08 | Etiquetas en español | ✅ |

> KT-03 detectó un desajuste real: `parseVitals` leía el epoch como `u64` en el
> offset 8, mientras el firmware lo envía como `u32` en el offset 6. Corregido en
> `BleProtocol.kt` antes de continuar.

## 5. Simulación y compilación

| ID | Qué | Cómo | Resultado |
|---|---|---|---|
| SI-01 | Modelo sintético | `train_voice_model.py --synthetic` | ✅ `model.bin` 4 416 B |
| SI-02 | Exportación a C | `voice_model_demo.c` | ✅ compila |
| SI-03 | Paquetes BLE cruzados | bytes generados a mano en las pruebas | ✅ |
| SI-04 | Firmware | `idf.py build` | ✅ |
| SI-05 | Imagen SPIFFS | `spiffsgen.py` | ✅ 1 MB |
| SI-06 | App Android | `:app:assembleDebug` | ✅ APK 136 MB (debug) |
| SI-07 | Pruebas Android | `:app:testDebugUnitTest` | ⚠️ ver §6 |

## 6. Fallos preexistentes en Android

`MedicationLabelParserTest` (3 pruebas) falla **antes y después** de esta
migración: el parser de etiquetas de medicamentos no extrae concentración y
presentación como espera la prueba. No pertenece al alcance del ESP32-S3 y no se
ha modificado para no cambiar el comportamiento de la app sin una decisión de
producto. Además, en el commit base `SyncSafetyTest` no compilaba (firmaba
`RemoteSnapshot.download` con dos colecciones cuando el código ya usa tres); se
actualizó la prueba a la firma real.

## 7. Pruebas que requieren hardware físico (pendientes)

Estas pruebas están especificadas para ejecutarse en la placa; **no se han
realizado** y no se presentan como superadas.

| ID | Qué | Procedimiento | Criterio |
|---|---|---|---|
| HW-01 | Arranque | flashear y abrir monitor | logo, pantalla principal, sin reinicios |
| HW-02 | Táctil | tocar las 6 pantallas | navegación correcta, sin zonas muertas |
| HW-03 | MAX30102 | dedo en el sensor 30 s | bpm y SpO₂ estables, calidad > 50 |
| HW-04 | Sin dedo | retirar el dedo | ceros, sin valores inventados |
| HW-05 | Caída real controlada | colchoneta, 3 caídas | alerta en < 3 s, cuenta regresiva audible |
| HW-06 | Falsos positivos | caminar, sentarse, subir escaleras 10 min | 0 alertas |
| HW-07 | Cancelación | «Estoy bien» durante la cuenta | alerta cancelada y evento 4 |
| HW-08 | Voz «ayuda» | 10 repeticiones a 30 cm | ≥ 8 detecciones |
| HW-09 | Voz normal | conversación 10 min | 0 alertas |
| HW-10 | Ruido | TV/música 10 min | 0 alertas |
| HW-11 | BLE | app conectada 1 h | sin desconexiones, STATUS cada 1 s |
| HW-12 | Evento + ACK | caída con app en segundo plano | alerta Android, evento confirmado |
| HW-13 | Wi-Fi | configurar credenciales | IP publicada, `/health` responde |
| HW-14 | Pinning | huella distinta | app rechaza la conexión |
| HW-15 | Batería | uso normal 8 h | consumo medido, aviso < 20 % |
| HW-16 | Sin Internet | modo avión en el router | BLE y alertas siguen funcionando |
| HW-17 | Reinicio | apagar/encender | eventos y configuración persisten |
| HW-18 | Modelo real | cargar modelo entrenado | `modelLoaded=true`, pruebas HW-08/09 |

## 8. Cómo reproducir las pruebas automatizadas

```bash
# Firmware (host)
cd firmware/esp32s3_axtarget_care/test/host && make test

# Firmware (compilación)
cd firmware/esp32s3_axtarget_care && . $HOME/esp-idf/export.sh && idf.py build

# Android
echo "sdk.dir=$HOME/Android/Sdk" > local.properties   # ruta local, no se versiona
./gradlew :app:testDebugUnitTest
./gradlew :app:assembleDebug
```

En este entorno las pruebas de Android necesitaron un JDK completo (no solo JRE)
y ejecutar `aapt2` de x86-64 sobre ARM64 mediante `qemu-user-static`; son
detalles del entorno de compilación, no del proyecto.

## 9. Registro de la ejecución

| Fecha | Qué | Resultado |
|---|---|---|
| 2026-12-04 | `make test` (falldet, voice, ble) | 53 comprobaciones, 0 fallos |
| 2026-12-04 | `idf.py build` | OK, bin 1 679 392 B |
| 2026-12-04 | `:app:testDebugUnitTest` | 142 pruebas, 139 OK, 3 preexistentes |
| 2026-12-04 | `:app:assembleDebug` | OK, APK debug |

Las pruebas de hardware (HW-01…18) quedan pendientes de la placa física.
