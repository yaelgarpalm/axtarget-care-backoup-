# Modelo de voz local: dataset, entrenamiento y exportación

El firmware incluye un clasificador de audio que distingue **ruido**, **voz
normal** y **solicitud de ayuda** («ayuda», «auxilio»). Funciona sin Internet y
sin servicios externos. Este documento explica el pipeline implementado y, sobre
todo, qué está validado y qué falta por validar.

## 1. Qué hace y qué no hace

**Hace**

- Captura continua del micrófono I²S (16 kHz, 32 bits, canal derecho).
- Detección de actividad de voz por energía: `rms > 220` **y** `rms > 2·piso_ruido + 60`,
  con el piso de ruido actualizado por media exponencial (15/16).
- Ventanas de 1,024 s (16 384 muestras) con solape del 50 %.
- MFCC en C: trama 512, salto 320, 26 filtros mel entre 20 y 7600 Hz, DCT de
  13 coeficientes, 10 bloques × 5 tramas = **130 características** con
  normalización de media (CMN).
- MLP 130 → 32 → 3 en int8 (magic `AXVM`, versión 1).
- Votación 2 de 3 ventanas consecutivas antes de aceptar «ayuda».
- Enfriamiento de 8 s entre solicitudes para no repetir alertas.
- Umbral de confianza configurable (por defecto 75 %, ajustable por pantalla o
  BLE `CONFIG`).

**No hace**

- No reconoce frases arbitrarias ni identifica hablantes.
- No transcribe audio.
- No usa la nube.
- No garantiza la detección de todas las formas de pedir ayuda.

## 2. Estados que publica

| Clase | Código | Evento | Uso |
|---|---|---|---|
| Ruido | 0 | — | se ignora |
| Voz normal | 1 | — | se ignora (no alerta) |
| Solicitud de ayuda | 2 | `voice_help_detected` → `EVENTS` tipo 2 | alerta local + BLE |
| Sin reconocer | 3 | — | se registra en el log |

El estado también aparece en `STATUS` (flag de voz activa) y en la pantalla
principal («voz: activada / desactivada»).

## 3. Estructura del modelo

```
offset  bytes  campo
0       4      magic "AXVM" (0x4D565841)
4       2      versión (1)
6       2      entradas (130)
8       2      ocultas (32)
10      2      salidas (3)
12      4      escala de cuantización de W1 (float)
16      4      escala de b1 (float)
20      4      escala de W2 (float)
24      ...    W1 int8 [130×32]
...     ...    b1 int8 [32]
...     ...    W2 int8 [32×3]
...     ...    b2 int8 [3]
```

El firmware valida tamaño, magic y versión antes de usar el modelo; si falla,
carga el de demostración y lo indica con `demo_model = true`.

## 4. Dataset esperado

El script `tools/voice_model/train_voice_model.py` busca esta estructura:

```
dataset/
├── noise/     # ventilador, TV, calle, silencio de casa…
├── speech/    # conversación normal, sin pedir ayuda
└── help/      # "ayuda", "auxilio", "ayúdame", "necesito ayuda"…
```

- Formato WAV PCM 16 bits, mono, 16 kHz (el script también acepta otras
  frecuencias si `wave` las declara; conviene remuestrear antes).
- Ventanas de 1 s a 1,5 s, sin recortar la palabra.
- Al menos **300 ejemplos por clase** de personas distintas, edades, acentos y
  distancias al micrófono; mínimo 15 hablantes por clase.
- Graba con el micrófono de la placa o con un teléfono a 20–40 cm, en el mismo
  tipo de entorno donde se usará.
- Separa hablantes entre entrenamiento y validación (el script usa validación
  cruzada simple; no hay fuga de hablante si organizas carpetas por persona).

> No se incluyen grabaciones reales en el repositorio: son datos biométricos.
> El modelo de demostración se generó con datos sintéticos y **no** se ha
> validado con voces reales.

## 5. Entrenamiento

```bash
cd tools/voice_model
python3 train_voice_model.py --dataset /ruta/al/dataset --out build
```

Salidas:

| Archivo | Uso |
|---|---|
| `build/model.bin` | modelo int8 para SPIFFS |
| `build/voice_model_demo.c` | modelo como arreglo C (solo para el demo) |

El entrenamiento es un MLP con descenso de gradiente, 400 épocas y
cuantización simétrica por tensor. No requiere TensorFlow: solo NumPy.

### Modelo de demostración

```bash
python3 train_voice_model.py --synthetic --out build
```

Genera 240 ejemplos sintéticos por clase. Sirve para probar el pipeline completo
(compilación, carga, votación, evento BLE), **no** para detectar ayuda real. En
la placa, `STATUS` bit 7 (`modelLoaded`) permanece apagado cuando el modelo es el
demo, y el log lo advierte al arrancar.

## 6. Instalación en la placa

```bash
cp tools/voice_model/build/model.bin firmware/esp32s3_axtarget_care/data/voice_model.bin
cd firmware/esp32s3_axtarget_care
idf.py build flash
```

`main/CMakeLists.txt` genera la imagen SPIFFS de la partición `storage`
(1 MB) con el contenido de `data/`. Al arrancar, `axt_voice_reload_model()` lee
`/spiffs/voice_model.bin`; si no existe, usa el demo.

Para sustituirlo sin reflashear hace falta subir el archivo a SPIFFS (por
ejemplo con `idf.py spiffs-flash` personalizado o un endpoint HTTPS nuevo). Ese
endpoint **no está implementado**; hoy la vía soportada es recompilar y flashear.

## 7. Ajuste en campo

| Ajuste | Dónde | Efecto |
|---|---|---|
| Umbral | Configuración → umbral de voz (50–95 %) | más alto = menos falsos positivos, menos sensibilidad |
| Volumen del micrófono | hardware (no hay AGC) | acerca la pulsera al habla |
| Enfriamiento | `HELP_COOLDOWN_MS` (8 s) | evita alertas repetidas |
| Votación | `axt_vote` (2 de 3) | subirlo a 3 de 3 reduce falsos positivos |

Recomendaciones:

1. Calibra el umbral en el entorno real de la persona (casa, TV encendida).
2. Prueba con voz normal y con voz débil; documenta ambos resultados.
3. Si hay muchas falsas alarmas, sube el umbral antes de tocar el modelo.

## 8. Evaluación honesta

| Aspecto | Estado |
|---|---|
| Pipeline MFCC + MLP en C | implementado y probado en host (`test_voice`, 19 comprobaciones) |
| Carga del modelo y validación de cabecera | probado en host |
| Votación 2 de 3 y enfriamiento | probado en host |
| Entrenamiento con voces reales | **pendiente**: no hay dataset en el repositorio |
| Tasa de acierto/falsos positivos con personas | **pendiente**: requiere grabaciones y pruebas en placa |
| Detección con ruido de fondo fuerte | **pendiente** de medir |

No se publican porcentajes de precisión porque no se han medido. El modelo demo
solo demuestra que el sistema funciona de extremo a extremo.

## 9. Privacidad

- El audio se procesa en RAM y no se guarda ni se envía.
- Solo se transmite el evento (tipo, confianza, fecha), no la voz.
- Las grabaciones para entrenar deben permanecer fuera del repositorio y
  tratarse según el consentimiento de cada persona.
