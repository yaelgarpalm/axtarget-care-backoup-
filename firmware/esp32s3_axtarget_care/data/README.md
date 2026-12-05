# Contenido de la partición SPIFFS (`storage`, 1 MB)

Esta carpeta se empaqueta como imagen SPIFFS al compilar
(`spiffs_create_partition_image(storage ../data FLASH_IN_PROJECT)` en
`main/CMakeLists.txt`). Los archivos se montan en `/spiffs`.

## Modelo de voz

1. Genera el modelo con `tools/voice_model/train_voice_model.py` (ver
   `docs/esp32s3/06-modelo-voz.md`).
2. Copia `tools/voice_model/build/model.bin` aquí como `voice_model.bin`.
3. Compila y flashea: `idf.py build flash`.

Al arrancar, `axt_voice_reload_model()` intenta leer `/spiffs/voice_model.bin`;
si no existe o está corrupto, usa el modelo de DEMOSTRACIÓN compilado y lo
reporta por el log y por el flag `modelLoaded` de `STATUS`.

> No guardes aquí grabaciones de voz ni datos personales: la partición se
> incluye en el firmware y puede distribuirse con él.
