#!/usr/bin/env python3

import argparse
import json
import mimetypes
import os
import sys
import urllib.error
import urllib.request
import uuid


def build_url(host: str) -> str:
    if host.startswith("http://") or host.startswith("https://"):
        if host.endswith("/api/update"):
            return host
        return host.rstrip("/") + "/api/update"
    return f"http://{host}/api/update"


def build_multipart_body(field_name: str, file_name: str, content: bytes, boundary: str) -> bytes:
    content_type = mimetypes.guess_type(file_name)[0] or "application/octet-stream"
    lines = [
        f"--{boundary}\r\n".encode(),
        (
            f'Content-Disposition: form-data; name="{field_name}"; filename="{os.path.basename(file_name)}"\r\n'
        ).encode(),
        f"Content-Type: {content_type}\r\n\r\n".encode(),
        content,
        b"\r\n",
        f"--{boundary}--\r\n".encode(),
    ]
    return b"".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description="Upload firmware to ESP32 display via HTTP OTA")
    parser.add_argument("--firmware", required=True, help="Path to firmware.bin")
    parser.add_argument("--host", required=True, help="Target host, host:port, or base URL")
    args = parser.parse_args()

    firmware_path = os.path.abspath(args.firmware)
    if not os.path.isfile(firmware_path):
        print(f"Firmware file not found: {firmware_path}", file=sys.stderr)
        return 2

    with open(firmware_path, "rb") as firmware_file:
        firmware_bytes = firmware_file.read()

    boundary = f"esp32s3-ota-{uuid.uuid4().hex}"
    body = build_multipart_body("firmware", firmware_path, firmware_bytes, boundary)

    request = urllib.request.Request(build_url(args.host), method="POST", data=body)
    request.add_header("Content-Type", f"multipart/form-data; boundary={boundary}")
    request.add_header("Content-Length", str(len(body)))
    admin_password = os.environ.get("ESP32SCREENSERVER_ADMIN_PASSWORD", "").strip()
    if admin_password:
        request.add_header("X-Admin-Password", admin_password)

    try:
        with urllib.request.urlopen(request, timeout=120) as response:
            response_body = response.read().decode("utf-8", errors="replace")
            print(response_body)
            try:
                payload = json.loads(response_body)
                if not payload.get("ok", False):
                    print("OTA update rejected by device", file=sys.stderr)
                    return 1
            except json.JSONDecodeError:
                pass
            return 0
    except urllib.error.HTTPError as error:
        response_body = error.read().decode("utf-8", errors="replace")
        print(response_body, file=sys.stderr)
        return 1
    except urllib.error.URLError as error:
        print(f"OTA upload failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
