#!/usr/bin/env python3
"""
Entrenamiento y exportación del modelo de palabras clave de AxTarget Care.

Entradas: carpetas de WAV mono 16 kHz (una por clase)
    dataset/noise/*.wav    ruido de fondo
    dataset/speech/*.wav   voz normal que no pide ayuda
    dataset/help/*.wav     "ayuda", "auxilio", "ayúdame"

Salidas:
    build/model.bin       modelo para /spiffs/voice_model.bin (subir por BLE/SD)
    build/model_data.c    modelo incrustado (demostración) para el firmware

El extractor MFCC replica axt_mfcc.c (trama 512, salto 320, 26 mel, DCT 13,
agrupación 10x5, CMN). Solo requiere numpy.

Uso:
    python3 train_voice_model.py --dataset ../.. --out build
    python3 train_voice_model.py --synthetic --out build   # modelo de DEMO

El modelo sintético sirve para probar la cadena completa, NO para detectar
voces reales: su precisión con personas no está medida.
"""
import argparse
import glob
import math
import os
import struct
import wave

import numpy as np

SR = 16000
FRAME = 512
HOP = 320
WINDOW = 16384
N_MEL = 26
N_FFT = 512
N_COEFFS = 13
BLOCKS = 10
FEATURES = BLOCKS * N_COEFFS
CLASSES = ["noise", "speech", "help"]
MAGIC = 0x4D565841  # "AXVM"
VERSION = 1


def read_wav(path):
    with wave.open(path, "rb") as w:
        assert w.getnchannels() == 1, f"{path}: se espera mono"
        assert w.getframerate() == SR, f"{path}: se espera {SR} Hz"
        assert w.getsampwidth() == 2, f"{path}: se espera 16 bits"
        data = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2")
    return data.astype(np.float64) / 32768.0


def mel_filterbank():
    def hz2mel(f):
        return 2595.0 * math.log10(1.0 + f / 700.0)

    def mel2hz(m):
        return 700.0 * (10 ** (m / 2595.0) - 1.0)

    lo, hi = hz2mel(20.0), hz2mel(7600.0)
    pts = [mel2hz(lo + (hi - lo) * i / (N_MEL + 1)) for i in range(N_MEL + 2)]
    bins = [int(math.floor((N_FFT + 1) * f / SR)) for f in pts]
    bins = [min(max(b, 0), N_FFT // 2) for b in bins]
    fb = np.zeros((N_MEL, N_FFT // 2 + 1))
    for m in range(1, N_MEL + 1):
        l, c, r = bins[m - 1], bins[m], bins[m + 1]
        for k in range(l, c):
            fb[m - 1, k] = (k - l) / (c - l)
        for k in range(c, r + 1):
            fb[m - 1, k] = (r - k) / (r - c)
    return fb


def dct_matrix():
    m = np.arange(N_MEL)
    d = np.zeros((N_COEFFS, N_MEL))
    for c in range(N_COEFFS):
        scale = math.sqrt(1.0 / N_MEL) if c == 0 else math.sqrt(2.0 / N_MEL)
        d[c] = scale * np.cos(math.pi * c * (m + 0.5) / N_MEL)
    return d


HANN = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(FRAME) / (FRAME - 1))
FB = mel_filterbank()
DCT = dct_matrix()


def mfcc_frame(x):
    x = x - np.mean(x)
    spec = np.fft.rfft(x * HANN, n=N_FFT)
    power = spec.real ** 2 + spec.imag ** 2
    logmel = np.log(FB @ power + 1e-10)
    return DCT @ logmel


def features(pcm):
    if len(pcm) < WINDOW:
        pcm = np.pad(pcm, (0, WINDOW - len(pcm)))
    pcm = pcm[:WINDOW]
    frames = np.stack([mfcc_frame(pcm[f * HOP:f * HOP + FRAME]) for f in range(50)])
    pooled = frames.reshape(BLOCKS, 5, N_COEFFS).mean(axis=1)
    return (pooled - pooled.mean(axis=0)).reshape(-1)


def load_dataset(root):
    xs, ys = [], []
    for label, name in enumerate(CLASSES):
        for path in sorted(glob.glob(os.path.join(root, name, "*.wav"))):
            pcm = read_wav(path)
            for start in range(0, max(1, len(pcm) - WINDOW + 1), WINDOW // 2):
                chunk = pcm[start:start + WINDOW]
                if len(chunk) < WINDOW:
                    break
                xs.append(features(chunk))
                ys.append(label)
    return np.array(xs), np.array(ys)


def synthetic_dataset(seed=7, n_per_class=240):
    """Señales sintéticas para un modelo de DEMOSTRACIÓN (no voces reales)."""
    rng = np.random.default_rng(seed)
    t = np.arange(WINDOW) / SR
    xs, ys = [], []
    for label in range(3):
        for _ in range(n_per_class):
            noise = rng.normal(0, 1, WINDOW)
            if label == 0:
                sig = noise * rng.uniform(0.01, 0.06)
            else:
                f0 = rng.uniform(90, 240)
                n_syl = rng.integers(2, 5)
                env = np.zeros(WINDOW)
                edges = np.linspace(0, WINDOW, n_syl + 1, dtype=int)
                for a, b in zip(edges[:-1], edges[1:]):
                    env[a:b] = np.hanning(b - a)
                if label == 2:  # "ayuda": tres sílabas marcadas y agudas
                    env = np.zeros(WINDOW)
                    for k, frac in enumerate((0.12, 0.45, 0.78)):
                        a = int(frac * WINDOW)
                        b = min(WINDOW, a + WINDOW // 5)
                        env[a:b] = np.hanning(b - a)
                    f0 *= 1.25
                sig = sum(np.sin(2 * np.pi * f0 * h * t + h) / h for h in range(1, 9))
                sig = sig * env * rng.uniform(0.08, 0.3) + noise * rng.uniform(0.005, 0.03)
            xs.append(features(sig))
            ys.append(label)
    return np.array(xs), np.array(ys)


def train(x, y, hidden=32, epochs=400, lr=0.01, seed=1):
    rng = np.random.default_rng(seed)
    n, d = x.shape
    w1 = rng.normal(0, math.sqrt(2.0 / d), (d, hidden))
    b1 = np.zeros(hidden)
    w2 = rng.normal(0, math.sqrt(2.0 / hidden), (hidden, 3))
    b2 = np.zeros(3)
    params = [w1, b1, w2, b2]
    m = [np.zeros_like(p) for p in params]
    v = [np.zeros_like(p) for p in params]
    beta1, beta2, eps = 0.9, 0.999, 1e-8
    y_onehot = np.eye(3)[y]

    for step in range(1, epochs + 1):
        h_pre = x @ w1 + b1
        h = np.maximum(h_pre, 0)
        logits = h @ w2 + b2
        logits -= logits.max(axis=1, keepdims=True)
        p = np.exp(logits)
        p /= p.sum(axis=1, keepdims=True)
        loss = -np.mean(np.log(p[np.arange(n), y] + 1e-12))

        g_logits = (p - y_onehot) / n
        g_w2 = h.T @ g_logits
        g_b2 = g_logits.sum(axis=0)
        g_h = (g_logits @ w2.T) * (h_pre > 0)
        g_w1 = x.T @ g_h
        g_b1 = g_h.sum(axis=0)
        grads = [g_w1, g_b1, g_w2, g_b2]

        for i, (param, grad) in enumerate(zip(params, grads)):
            m[i] = beta1 * m[i] + (1 - beta1) * grad
            v[i] = beta2 * v[i] + (1 - beta2) * grad ** 2
            m_hat = m[i] / (1 - beta1 ** step)
            v_hat = v[i] / (1 - beta2 ** step)
            param -= lr * m_hat / (np.sqrt(v_hat) + eps)
        if step % 100 == 0:
            acc = np.mean(np.argmax(p, axis=1) == y)
            print(f"  época {step:4d}  pérdida {loss:.4f}  exactitud {acc * 100:.1f}%")

    h = np.maximum(x @ w1 + b1, 0)
    logits = h @ w2 + b2
    acc = np.mean(np.argmax(logits, axis=1) == y)
    print(f"Exactitud final sobre el conjunto de entrenamiento: {acc * 100:.1f}%")
    print("NOTA: no sustituye una validación con grabaciones reales (ver docs).")
    return w1, b1, w2, b2


def quantize(w):
    scale = float(np.max(np.abs(w)) / 127.0) or 1e-6
    q = np.clip(np.round(w / scale), -127, 127).astype(np.int8)
    return q, scale


def export(w1, b1, w2, b2, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    q1, s1 = quantize(w1)
    q2, s2 = quantize(w2)
    q1 = q1.T  # (hidden, n_in) para el runtime en C
    q2 = q2.T  # (n_out, hidden)

    blob = struct.pack("<IHHHHff", MAGIC, VERSION, w1.shape[0], w1.shape[1], w2.shape[1], s1, s2)
    blob += q1.tobytes()
    blob += b1.astype("<f4").tobytes()
    blob += q2.tobytes()
    blob += b2.astype("<f4").tobytes()

    bin_path = os.path.join(out_dir, "model.bin")
    with open(bin_path, "wb") as f:
        f.write(blob)

    def carray(name, data, ctype):
        values = ", ".join(str(int(v)) for v in np.asarray(data).reshape(-1))
        return f"static const {ctype} {name}[] = {{{values}}};\n"

    c_path = os.path.join(out_dir, "voice_model_demo.c")
    with open(c_path, "w") as f:
        f.write("/* Generado por tools/voice_model/train_voice_model.py. No editar a mano.\n")
        f.write(" * Modelo de DEMOSTRACIÓN: no validado con voces reales. */\n")
        f.write('#include <stddef.h>\n#include <stdint.h>\n\n')
        f.write(carray("demo_w1", q1, "int8_t"))
        f.write(carray("demo_b1", b1, "float"))
        f.write(carray("demo_w2", q2, "int8_t"))
        f.write(carray("demo_b2", b2, "float"))
        f.write("\nconst uint8_t axt_voice_demo_model[] = {\n")
        for i in range(0, len(blob), 16):
            f.write("    " + ", ".join(f"0x{b:02x}" for b in blob[i:i + 16]) + ",\n")
        f.write("};\n")
        f.write(f"const size_t axt_voice_demo_model_len = sizeof(axt_voice_demo_model);\n")
        f.write("/* buffers auxiliares para que el enlazador no los elimine */\n")
        f.write("const void *const axt_voice_demo_refs[] = {demo_w1, demo_b1, demo_w2, demo_b2};\n")

    print(f"Escrito {bin_path} ({len(blob)} bytes) y {c_path}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dataset", default=None, help="carpeta con noise/ speech/ help/")
    ap.add_argument("--synthetic", action="store_true", help="modelo de demostración")
    ap.add_argument("--out", default="build")
    ap.add_argument("--hidden", type=int, default=32)
    args = ap.parse_args()

    if args.synthetic:
        x, y = synthetic_dataset()
    elif args.dataset:
        x, y = load_dataset(args.dataset)
        if len(x) < 30:
            raise SystemExit("Muy pocas ventanas: se necesitan al menos 10 WAV por clase")
    else:
        raise SystemExit("Indica --dataset o --synthetic")
    print(f"Ventanas: {len(x)}  clases: {np.bincount(y)}")
    w1, b1, w2, b2 = train(x, y, hidden=args.hidden)
    export(w1, b1, w2, b2, args.out)


if __name__ == "__main__":
    main()
