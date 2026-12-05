# Herramientas, dependencias y flasheo de AxTarget Care

Esta guía acompaña la migración a **Waveshare ESP32-S3-Touch-LCD-1.46**. El Arduino UNO Q y su flujo Android siguen siendo compatibles; la app solo activa la conexión ESP32-S3 cuando se pulsa «Conectar pulsera ESP32-S3».

## 1. Herramientas necesarias

### Firmware ESP32-S3

- ESP-IDF **v5.3.2**.
- Python 3.10–3.12, Git, CMake y Ninja. CMake/Ninja quedan disponibles al ejecutar `export.sh` de ESP-IDF.
- Cable USB-C de datos; un cable de solo carga no sirve.
- Driver USB de la placa en Windows: CH343 o CP210x, según el lote. En Linux y macOS normalmente basta el driver del sistema.
- Opcional: `nRF Connect` para inspeccionar BLE y `openssl`/`curl` para comprobar HTTPS.

Dependencias descargadas por el Component Manager en la primera compilación: LVGL 8.3.x y `espressif/mdns`. Se necesita Internet solo para descargarlas; la detección de caídas, la voz local y la interfaz no dependen de Internet durante el uso.

### App Android

- Android Studio actualizado.
- JDK 17 o posterior compatible con el Gradle Wrapper 9.3.1.
- Android SDK 36 y Build Tools instalados.
- Un teléfono Android 7.0/API 24 o posterior para probar.
- Para Google: Google Play Services actualizado en el teléfono, un proyecto OAuth de Google y un proyecto Supabase configurados.

No se necesita `google-services.json` para este proyecto: el Client ID Web entra mediante `AXTARGET_GOOGLE_WEB_CLIENT_ID` y la app no guarda secretos privados de OAuth.

## 2. Instalar ESP-IDF

### Linux/macOS

```bash
git clone -b v5.3.2 --recursive https://github.com/espressif/esp-idf.git "$HOME/esp-idf"
cd "$HOME/esp-idf"
./install.sh esp32s3
. ./export.sh
idf.py --version
```

En cada terminal nueva:

```bash
. "$HOME/esp-idf/export.sh"
```

### Windows PowerShell

Instala Git, Python y el instalador oficial **ESP-IDF Tools Installer** seleccionando ESP-IDF v5.3.2 y el objetivo ESP32-S3. Abre después **ESP-IDF PowerShell** y verifica:

```powershell
idf.py --version
```

Si Windows no reconoce la placa, instala el driver CH343 o CP210x correspondiente y vuelve a conectar el USB.

## 3. Compilar el firmware

```bash
cd firmware/esp32s3_axtarget_care
. "$HOME/esp-idf/export.sh"       # Linux/macOS; en Windows usa ESP-IDF PowerShell
idf.py set-target esp32s3          # solo la primera vez
idf.py build
```

Si se quiere usar un modelo de voz propio, cópialo antes de compilar:

```bash
cp /ruta/voice_model.bin data/voice_model.bin
idf.py build
```

El modelo demo incluido no representa precisión clínica y debe sustituirse/validarse con voces reales antes de usarlo fuera de pruebas.

## 4. Identificar el puerto USB

- Linux: `ls /dev/ttyACM* /dev/ttyUSB* 2>/dev/null`.
- macOS: `ls /dev/cu.usb*`.
- Windows PowerShell: `Get-CimInstance Win32_SerialPort | Select-Object DeviceID,Name`.

Conecta la placa directamente, no a través de un hub que solo cargue. En Linux, si aparece permiso denegado, agrega tu usuario al grupo serial y vuelve a iniciar sesión:

```bash
sudo usermod -aG dialout "$USER"
```

## 5. Flashear la placa

Con la placa conectada:

```bash
cd firmware/esp32s3_axtarget_care
. "$HOME/esp-idf/export.sh"
idf.py -p /dev/ttyACM0 flash monitor
```

Sustituye `/dev/ttyACM0` por el puerto real. En macOS usa, por ejemplo, `/dev/cu.usbmodemXXXX`; en Windows, `COM4`:

```powershell
idf.py -p COM4 flash monitor
```

`idf.py flash` escribe bootloader, tabla de particiones, aplicación y la imagen SPIFFS (`storage.bin`) generada desde `data/`. Por ello, el modelo `data/voice_model.bin` queda incluido cuando existe al compilar. Para flashear explícitamente solo la imagen de datos, después de `idf.py build` se puede usar el offset de la partición `storage`:

```bash
esptool --chip esp32s3 --port PORT write-flash 0x410000 build/storage.bin
```

En la práctica se recomienda `idf.py flash`, porque mantiene coordinados los offsets de todas las particiones. El comando manual solo actualiza SPIFFS y no reemplaza el firmware.

### Modo BOOT/RESET

Si el puerto desaparece o `esptool` no entra en modo descarga:

1. Desconecta y conecta el USB.
2. Mantén presionado **BOOT**.
3. Pulsa y suelta **RESET**.
4. Suelta **BOOT** cuando aparezca el puerto serie.
5. Repite el comando de flasheo.

Para borrar completamente NVS, Wi-Fi, token HTTPS, eventos y datos persistentes antes de una prueba limpia:

```bash
idf.py -p PORT erase-flash
idf.py -p PORT flash monitor
```

Usa `erase-flash` solo cuando sea aceptable perder la configuración almacenada.

## 6. Qué verificar en el monitor

```text
idf.py -p PORT monitor
```

Debe anunciarse como `AxTarget S3`, inicializarse la pantalla de 412×412, aparecer la interfaz LVGL y detectarse el servicio BLE. La validación de MAX30102, QMI8658, táctil, micrófono, batería, caídas y audio requiere la placa física; las pruebas host del repositorio no sustituyen esas comprobaciones.

## 7. Inicio de sesión con Google en Android

La app usa primero Credential Manager con el **Client ID OAuth Web** y envía a Supabase el ID token más el nonce original. Si el proveedor nativo falla o el teléfono no tiene Credential Manager actualizado, la app abre automáticamente el flujo OAuth de Supabase en el navegador como respaldo. El callback vuelve a `com.axtarget.care://auth-callback` y se valida con PKCE.

Configura todos estos valores fuera del repositorio:

1. Google Auth Platform: cliente OAuth **Web** con el callback exacto `https://<PROYECTO>.supabase.co/auth/v1/callback`.
2. Google Auth Platform: cliente OAuth **Android** con paquete `com.axtarget.care` y la huella SHA-1 del certificado que firma el APK instalado.
3. Supabase → Authentication → Providers → Google: Client IDs en este orden: Web,Android; secreto del cliente Web en el Dashboard.
4. Supabase → URL Configuration → Redirect URLs: `com.axtarget.care://auth-callback`.
5. Entorno de compilación local: `AXTARGET_GOOGLE_WEB_CLIENT_ID=<ID_WEB>.apps.googleusercontent.com`.

El archivo JSON `client_secret_*.json` que se recibió para esta revisión declara `installed`, por lo que corresponde a una aplicación de escritorio y no es el Client ID Web requerido por este flujo. No lo copies al repositorio ni lo uses como `AXTARGET_GOOGLE_WEB_CLIENT_ID`; crea un cliente OAuth **Web application** adicional y conserva el JSON privado fuera del proyecto. El cliente Android es otro registro independiente.

Para el APK debug generado en este entorno, la huella de la clave debug es:

```text
SHA-1: 47:F0:DE:7B:81:CE:68:04:5E:B1:B0:40:D6:BF:4D:1C:6B:8C:08:BF
```

No uses esa huella para una distribución release/Google Play: registra la huella del certificado release o la que muestra Play App Signing. Obtén cualquier huella local con:

```bash
keytool -list -v -keystore ~/.android/debug.keystore \
  -alias androiddebugkey -storepass android -keypass android \
  | grep -E 'SHA1:|SHA256:'
```

El error exacto `DEVELOPER_ERROR`, una pantalla que vuelve sin sesión o un mensaje de Client ID normalmente significa paquete/huella/Client ID mal registrados. No se debe copiar un secreto privado al APK ni al ZIP.

## 8. Pruebas y límites

- `test/host`: pruebas simuladas del protocolo BLE, detector de caídas y pipeline de voz.
- `idf.py build`: comprueba compilación, no sensores reales.
- `./gradlew :app:testDebugUnitTest`: pruebas unitarias Android.
- Teléfono y placa reales: necesarios para Google, callback del navegador, BLE, pantalla, táctil, MAX30102, QMI8658, caída, micrófono, Wi-Fi/HTTPS y batería.
- La demo de voz no está validada clínicamente.

Nunca incluyas `.env.local`, `local.properties`, tokens, claves privadas OAuth, certificados `.pem`/`.key`, `service_role`, APKs ni directorios `build/` en el código fuente compartido.
