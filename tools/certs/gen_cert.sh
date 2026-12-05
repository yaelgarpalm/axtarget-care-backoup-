#!/usr/bin/env bash
# Genera el certificado autofirmado del dispositivo ESP32-S3.
#
# La app Android fija la huella SHA-256 de este certificado (se publica por BLE
# en la característica INFO y NET). El certificado y la clave NO se versionan:
# cada compilación o cada unidad debe tener los suyos.
#
# Uso: tools/certs/gen_cert.sh <carpeta_salida> [CN] [días]
set -euo pipefail

out_dir="${1:?falta la carpeta de salida}"
cn="${2:-AxTarget Care ESP32-S3}"
days="${3:-3650}"
mkdir -p "$out_dir"

openssl ecparam -name prime256v1 -genkey -noout -out "$out_dir/prkey.pem"
openssl req -new -x509 -key "$out_dir/prkey.pem" -out "$out_dir/servercert.pem" \
    -days "$days" -subj "/CN=$cn" \
    -addext "subjectAltName=DNS:axtarget-care.local,IP:192.168.4.1" \
    -addext "basicConstraints=critical,CA:FALSE" \
    -addext "keyUsage=critical,digitalSignature,keyEncipherment" \
    -addext "extendedKeyUsage=serverAuth"

openssl x509 -in "$out_dir/servercert.pem" -noout -fingerprint -sha256 |
    sed 's/.*=//' | tr -d ':' | tr 'A-F' 'a-f' > "$out_dir/fingerprint.txt"
echo "Certificado generado en $out_dir (huella $(cat "$out_dir/fingerprint.txt"))"
