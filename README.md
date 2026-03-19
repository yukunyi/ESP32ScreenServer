# ESP32ScreenServer

`ESP32ScreenServer` is a PlatformIO firmware project for ESP32-S3 RGB display boards such as `ESP32S3-8048S070`.

It is designed for monitoring scenarios where an upstream system continuously pushes rendered images to the device and the device displays them immediately while exposing diagnostics, policy control, user priority, and OTA update capability.

## Features

- HTTP image upload with device-side validation and on-screen error feedback
- Persistent TCP binary stream protocol for continuous frame push
- JPEG, RGB565LE, RGB565LE RLE, and Index8 RLE frame support on TCP
- Waiting, timeout, standby, error, self-test, and firmware update screen states
- Built-in Vue 3 admin console embedded into firmware
- In-memory logs and image history
- User priority and TCP session arbitration
- OTA firmware update over HTTP

## Project Layout

- `src/main.cpp`: firmware entry and all HTTP/TCP/device logic
- `include/panel_display_adapter.h`: display adapter interface
- `src/panel_display_adapter.cpp`: Espressif display panel adapter
- `frontend/`: Vue 3 + Vite admin console
- `docs/display_protocol.md`: protocol reference
- `tools/build_frontend_assets.py`: builds the frontend and embeds assets

## Provisioning

This firmware no longer requires build-time Wi-Fi or admin password secrets.

Behavior:

- if Wi-Fi is not configured or connection keeps failing, the device starts a setup AP automatically
- AP provisioning is a standalone mode and does not require admin login
- AP SSID, AP password, and current IP are shown on the device screen
- Wi-Fi credentials and optional admin password are edited through the dedicated Security tab
- Security settings are persisted separately from system policy settings

## Build

Install frontend dependencies once:

```bash
cd frontend
npm install
cd ..
```

Build firmware:

```bash
proxy-run pio run -e esp32s3-display-ota
```

OTA upload:

```bash
ESP32SCREENSERVER_ADMIN_PASSWORD=<current-admin-password> proxy-run pio run -e esp32s3-display-ota -t upload
```

USB serial upload remains available through `esp32s3-display` if required for rescue.

## Admin Console

Open:

```text
http://<device-ip>/admin
```

Behavior:

- the page loads first
- admin APIs require the currently active admin password
- after login, the browser keeps the password in `sessionStorage`
- image push user keys remain independent from admin login

## Main Interfaces

- `GET /api/admin/auth`: returns admin auth requirement and current auth state
- `POST /api/admin/auth`: validates admin password
- `POST /api/upload`: HTTP image upload
- `GET /api/status`: runtime status
- `GET /api/config`: current runtime settings
- `GET /api/security`: Wi-Fi and admin security settings
- `GET /api/users`: push user and TCP session state
- `POST /api/update`: OTA firmware upload

Detailed transport definitions are in [docs/display_protocol.md](./docs/display_protocol.md).

## Storage Policy

LittleFS is only used for persisted configuration when the admin explicitly saves settings.

Persisted files are separated by purpose:

- `/config.txt`: system policy and user priority settings
- `/security.txt`: Wi-Fi credentials, hostname, and admin password

High-frequency paths such as:

- HTTP image upload
- TCP frame push
- frame cache
- runtime logs
- image history

run in memory only.

## Release Checklist

1. Boot once and verify the screen shows valid admin / AP provisioning information when needed.
2. Verify admin login works after boot.
3. Verify HTTP upload and TCP stream both render correctly.
4. Verify standby, timeout, and self-test screens.
5. Build and OTA using PlatformIO.
