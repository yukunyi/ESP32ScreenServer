# ESP32ScreenServer Display Protocol

Version: `1.0`

## 1. Scope

This document defines the two image transport interfaces exposed by `ESP32ScreenServer`:

- HTTP upload
- TCP persistent binary stream

The protocol is intended for device-side rendering of monitoring images with deterministic validation and structured result feedback.

## 2. Conventions

- All multi-byte integer fields in the TCP protocol use little-endian.
- Strings are UTF-8 and do not include a `\0` terminator.
- `MUST`, `SHOULD`, and `MAY` follow RFC 2119 semantics.
- Current TCP protocol identifier: `ESP32MON/3-JSONACK`

## 3. HTTP Upload

### 3.1 Overview

HTTP is intended for low-frequency push, manual testing, and debugging.

One request carries one image.

### 3.2 Request

| Field | Value | Description |
| --- | --- | --- |
| Endpoint | `/api/upload` | Fixed path |
| Method | `POST` | Fixed |
| Content-Type | `multipart/form-data` | Standard multipart upload |
| Auth Header | `X-Upload-Token: <httpKey>` | Optional; required when any HTTP user key is enabled |

Multipart fields:

| Field | Type | Required | Description |
| --- | --- | --- | --- |
| `file` | multipart file | Yes | Primary upload field |
| `image` | multipart file | No | Alias of `file` |

### 3.3 Validation Rules

| Item | Rule |
| --- | --- |
| Body size | MUST be less than or equal to configured upload limit |
| Extension | When enabled, MUST be `.jpg` or `.jpeg` |
| MIME | When enabled, MUST be a JPEG MIME type |
| Width | MUST be less than or equal to configured max width |
| Height | MUST be less than or equal to configured max height |
| Pixel count | MUST be less than or equal to configured max pixels |
| Format | MUST be baseline JPEG |

### 3.4 Response

The server returns UTF-8 JSON:

| Field | Type | Description |
| --- | --- | --- |
| `ok` | boolean | Success flag |
| `message` | string | Main result |
| `hint` | string | Optional troubleshooting hint |
| `stage` | string | Processing stage |
| `bytes` | number | Uploaded image bytes |
| `fileName` | string | Normalized file name |
| `validateMs` | number | Validation time |
| `renderMs` | number | Render time |
| `totalMs` | number | Total handling time |

## 4. TCP Persistent Stream

### 4.1 Overview

TCP is intended for continuous push on one long-lived socket.

The sender MUST fully read the ACK of the previous request before sending the next request.

### 4.2 Connection Parameters

| Field | Value |
| --- | --- |
| Transport | TCP |
| Endpoint | `tcp://<device-ip>:9100` |
| Protocol | `ESP32MON/3-JSONACK` |
| Request Magic | `EMF3` |
| Response Magic | `EMA3` |
| Request Header Size | `36` bytes |
| Response Header Size | `44` bytes |

### 4.3 Request Frame

```text
RequestFrame = RequestHeader(36)
             + TokenBytes[token_len]
             + FileNameBytes[file_name_len]
             + Payload[payload_len]
```

```text
| 00-03 | 04 | 05 | 06 | 07 | 08-09 | 10-13 | 14-17 | 18-19 | 20-21 | 22-23 | 24-25 | 26-27 | 28-35 |
| magic | ver | hs | op | cc | flags |   seq | payload | width | height | palette | token | fname | reserved |
```

| Field | Offset | Size | Type | Description |
| --- | --- | --- | --- | --- |
| `magic` | 0 | 4 | char[4] | MUST be `EMF3` |
| `version` | 4 | 1 | uint8 | MUST be `3` |
| `header_size` | 5 | 1 | uint8 | MUST be `36` |
| `opcode` | 6 | 1 | uint8 | Message type |
| `codec` | 7 | 1 | uint8 | Payload codec |
| `flags` | 8 | 2 | uint16 | Reserved for now; sender MUST set `0` |
| `seq` | 10 | 4 | uint32 | Sender sequence number |
| `payload_len` | 14 | 4 | uint32 | Payload byte length |
| `width` | 18 | 2 | uint16 | Required for raw pixel codecs; `0` for JPEG/control |
| `height` | 20 | 2 | uint16 | Required for raw pixel codecs; `0` for JPEG/control |
| `palette_count` | 22 | 2 | uint16 | Used only by `index8_rle`; otherwise `0` |
| `token_len` | 24 | 2 | uint16 | Token byte length |
| `file_name_len` | 26 | 2 | uint16 | File name byte length |
| `reserved` | 28 | 8 | bytes[8] | Sender MUST fill `0`; receiver MUST ignore |

### 4.4 Opcodes

| Opcode | Name | Description |
| --- | --- | --- |
| `1` | `push_frame` | Upload and render one frame |
| `2` | `ping_status` | Query runtime status |
| `3` | `clear_image` | Clear current image |
| `4` | `repaint_image` | Repaint current image |
| `5` | `query_availability` | Query whether the current session should send the next frame |

### 4.5 Codecs

| Codec | Name | Description |
| --- | --- | --- |
| `0` | `none` | MUST be used by control frames |
| `1` | `jpeg` | Baseline JPEG |
| `2` | `rgb565le` | Raw RGB565 little-endian |
| `3` | `rgb565le_rle` | RLE-compressed RGB565 |
| `4` | `index8_rle` | Indexed 8-bit RLE with RGB565 palette |

### 4.6 Payload Rules

| Opcode | Codec | Rule |
| --- | --- | --- |
| `1` | `1` | `payload = baseline JPEG bytes`, `width=0`, `height=0`, `palette_count=0` |
| `1` | `2` | `payload_len MUST equal width * height * 2` |
| `1` | `3` | `payload = repeat(run_length_le:uint16, pixel_rgb565le:uint16)` |
| `1` | `4` | `payload = palette_rgb565le[palette_count*2] + repeat(run_length_le:uint16, palette_index:uint8)` |
| `2/3/4/5` | `0` | `payload_len MUST be 0`, `width=0`, `height=0`, `palette_count=0` |

### 4.7 ACK Frame

```text
AckFrame = AckHeader(44) + AckBody[body_len]
```

```text
| 00-03 | 04 | 05 | 06 | 07 | 08-09 | 10-13 | 14-15 | 16-17 | 18-21 | 22-25 | 26-29 | 30-33 | 34-37 | 38-43 |
| magic | ver | hs | op | cc | status |   seq | width | height | frame_b | body_l | val_ms | rnd_ms | ttl_ms | reserved |
```

| Field | Offset | Size | Type | Description |
| --- | --- | --- | --- | --- |
| `magic` | 0 | 4 | char[4] | MUST be `EMA3` |
| `version` | 4 | 1 | uint8 | MUST be `3` |
| `header_size` | 5 | 1 | uint8 | MUST be `44` |
| `opcode` | 6 | 1 | uint8 | Echo of request opcode |
| `codec` | 7 | 1 | uint8 | Echo of request codec |
| `status_code` | 8 | 2 | uint16 | Processing status |
| `seq` | 10 | 4 | uint32 | Echo of request `seq` |
| `width` | 14 | 2 | uint16 | Output width |
| `height` | 16 | 2 | uint16 | Output height |
| `frame_payload_bytes` | 18 | 4 | uint32 | Echo of request `payload_len` |
| `body_len` | 22 | 4 | uint32 | ACK body length |
| `validate_ms` | 26 | 4 | uint32 | Validation time |
| `render_ms` | 30 | 4 | uint32 | Render time |
| `total_ms` | 34 | 4 | uint32 | Total handling time |
| `reserved` | 38 | 6 | bytes[6] | Currently zero-filled; client MUST ignore |

Important parsing rule:

- `seq` starts at byte offset `10`
- clients MUST parse it from offset `10`

### 4.8 ACK Body

ACK body is UTF-8 JSON.

| Opcode | Body |
| --- | --- |
| `push_frame` | `{ok, code, stage, message, hint}` |
| `clear_image` | `{ok, code, stage, message, hint}` |
| `repaint_image` | `{ok, code, stage, message, hint}` |
| `ping_status` | same structure as `GET /api/status` |
| `query_availability` | `{available, canRender, shouldSendFrame, queryRecommended, userPriority, highestPriority, onlineClients, lowerPriorityMode, reason, activeUser, activeSessionId, activePriority}` |

### 4.9 Order of Operations

1. Open one TCP connection.
2. Optionally send `query_availability`.
3. Send one request frame.
4. Read exactly `44` bytes of ACK header.
5. Read exactly `body_len` bytes of ACK body.
6. Only then send the next request frame.

## 5. Admin Authentication

The admin console uses a separate password-protected API:

- header: `X-Admin-Password: <ADMIN_PASSWORD>`
- auth endpoint: `GET /api/admin/auth` and `POST /api/admin/auth`
- provisioning AP mode disables admin authentication until Wi-Fi setup is saved

This admin password is independent from HTTP/TCP push user keys.
