/*
 * Runtime de red neuronal MLP (130 -> 32 -> 3) con pesos int8.
 *
 * Formato binario little-endian (generado por tools/voice_model/train_voice_model.py):
 *   u32 magic "AXVM" · u16 versión · u16 n_in · u16 n_hidden · u16 n_out
 *   f32 w1_scale · f32 w2_scale
 *   int8 w1[n_hidden][n_in] · f32 b1[n_hidden]
 *   int8 w2[n_out][n_hidden] · f32 b2[n_out]
 *
 * Sin dependencias de ESP-IDF: se prueba en el host (test/host/test_voice.c).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AXT_MODEL_MAGIC 0x4D565841u /* "AXVM" */
#define AXT_MODEL_VERSION 1u
#define AXT_MODEL_HEADER_BYTES 24u

typedef struct {
    uint16_t n_in;
    uint16_t n_hidden;
    uint16_t n_out;
    float w1_scale;
    float w2_scale;
    const int8_t *w1;
    const float *b1;
    const int8_t *w2;
    const float *b2;
} axt_model_t;

/** Valida el blob y rellena la estructura. No copia memoria. */
bool axt_model_parse(const uint8_t *blob, size_t len, axt_model_t *out);

/** Inferencia con softmax; probs debe tener n_out elementos. */
bool axt_model_forward(const axt_model_t *model, const float *x, float *probs);

/** Longitud mínima del blob para esas dimensiones. */
size_t axt_model_blob_size(uint16_t n_in, uint16_t n_hidden, uint16_t n_out);

#ifdef __cplusplus
}
#endif
