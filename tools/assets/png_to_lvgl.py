#!/usr/bin/env python3
"""
Convierte un PNG a un arreglo de bytes LVGL (LV_IMG_CF_TRUE_COLOR_ALPHA).

Cada píxel ocupa 3 bytes: color RGB565 little-endian + alfa. El arreglo se
declara como lv_img_dsc_t listo para lv_img_set_src.

Uso: png_to_lvgl.py entrada.png salida.c nombre [ancho]
"""
import sys

from PIL import Image


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def main():
    src, dst, name = sys.argv[1], sys.argv[2], sys.argv[3]
    width = int(sys.argv[4]) if len(sys.argv) > 4 else 120
    img = Image.open(src).convert("RGBA")
    ratio = width / img.width
    img = img.resize((width, max(1, round(img.height * ratio))), Image.LANCZOS)
    w, h = img.size
    px = img.load()

    data = bytearray()
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 8:
                r = g = b = 0
            c = rgb565(r, g, b)
            data += bytes((c & 0xFF, c >> 8, a))

    with open(dst, "w") as f:
        f.write("/* Generado por tools/assets/png_to_lvgl.py. No editar a mano. */\n")
        f.write('#include "lvgl.h"\n\n')
        f.write(f"static const uint8_t {name}_map[] = {{\n")
        for i in range(0, len(data), 16):
            f.write("    " + ", ".join(f"0x{b:02x}" for b in data[i:i + 16]) + ",\n")
        f.write("};\n\n")
        f.write(f"const lv_img_dsc_t {name} = {{\n")
        f.write("    .header.always_zero = 0,\n")
        f.write("    .header.w = %d,\n" % w)
        f.write("    .header.h = %d,\n" % h)
        f.write("    .header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA,\n")
        f.write("    .data_size = sizeof(%s_map),\n" % name)
        f.write("    .data = %s_map,\n" % name)
        f.write("};\n")
    print(f"{dst}: {w}x{h}, {len(data)} bytes")


if __name__ == "__main__":
    main()
