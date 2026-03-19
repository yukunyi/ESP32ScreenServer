export function buildUploadGuide(locale, ctx) {
  const isZh = locale === 'zh'
  const maxBody = `${Number(ctx.maxUploadKb || 0) * 1024} bytes`
  if (isZh) {
    return {
      title: 'HTTP 协议',
      summary: 'HTTP 上传适合低频推图、人工联调和故障排查。单次请求只处理一张图片，请求结束后立即返回 JSON 结果。',
      sections: [
        {
          title: '1. 范围与目的',
          kind: 'list',
          items: [
            '本文档定义设备 HTTP 上传接口的请求格式、校验规则、响应结构与错误处理行为。',
            '接口运行在标准 HTTP POST 之上，每个请求只处理一张图片。',
            '当前 HTTP 接口仅接受 JPEG 图片内容。'
          ]
        },
        {
          title: '2. 请求概览',
          kind: 'table',
          columns: ['字段', '值', '说明'],
          rows: [
            ['Endpoint', ctx.uploadEndpoint, '固定上传地址'],
            ['Method', 'POST', '固定为 POST'],
            ['Content-Type', 'multipart/form-data', '标准 multipart 上传'],
            ['Auth Header', ctx.uploadToken ? `X-Upload-Token: ${ctx.uploadToken}` : 'X-Upload-Token: <enabled_user_httpKey>', '匹配已启用用户的 HTTP Key'],
            ['Accepted Field', 'file | image', '推荐使用 file，image 为兼容别名']
          ]
        },
        {
          title: '3. 表单字段定义',
          kind: 'table',
          columns: ['字段', '类型', '必填', '规则'],
          rows: [
            ['file', 'multipart file', 'yes', '主上传字段'],
            ['image', 'multipart file', 'no', '兼容字段，与 file 等价'],
            ['filename', 'string', 'multipart 提供', '服务端会规范化，仅用于日志与状态展示']
          ]
        },
        {
          title: '4. 校验与限制',
          kind: 'table',
          columns: ['项', '规则', '当前值'],
          rows: [
            ['最大请求体', 'HTTP body 上限', maxBody],
            ['最大宽度', '解码后宽度不得超过上限', String(ctx.maxImageWidth)],
            ['最大高度', '解码后高度不得超过上限', String(ctx.maxImageHeight)],
            ['最大像素数', 'width * height 不得超过上限', String(ctx.maxImagePixels)],
            ['扩展名校验', '仅当策略开启时检查 .jpg/.jpeg', ctx.requireJpegExtension ? '已启用' : '未启用'],
            ['MIME 校验', '仅当策略开启时检查 image/jpeg 系列 MIME', ctx.requireJpegMime ? '已启用' : '未启用'],
            ['支持格式', '设备侧最终校验格式', 'baseline JPEG only']
          ]
        },
        {
          title: '5. 响应格式',
          kind: 'table',
          columns: ['字段', '类型', '说明'],
          rows: [
            ['ok', 'boolean', '是否成功'],
            ['message', 'string', '主结果文本'],
            ['hint', 'string', '补充提示，可为空'],
            ['stage', 'string', '处理阶段，如 request/auth/receiving/validate/decode/complete'],
            ['bytes', 'number', '实际处理的图片字节数'],
            ['fileName', 'string', '服务端记录的文件名'],
            ['validateMs', 'number', '校验耗时，毫秒'],
            ['renderMs', 'number', '渲染耗时，毫秒'],
            ['totalMs', 'number', '总耗时，毫秒']
          ]
        },
        {
          title: '6. 时序与行为',
          kind: 'steps',
          items: [
            '客户端发起一次 multipart/form-data POST。',
            '服务端完成认证、请求体接收、图片校验与渲染。',
            '服务端返回 JSON 响应，客户端根据 ok/message/hint/stage 决定后续处理。',
            '上传失败时，设备屏幕会直接显示错误信息。'
          ]
        }
      ]
    }
  }

  return {
    title: 'HTTP Protocol',
    summary: 'HTTP upload is intended for lower-frequency pushes, manual testing, and troubleshooting. Each request carries exactly one image and returns a JSON result immediately.',
    sections: [
      {
        title: '1. Scope',
        kind: 'list',
        items: [
          'This document defines the HTTP upload request format, validation rules, response schema, and error handling behavior.',
          'The interface runs on top of a standard HTTP POST request and processes one image per request.',
          'The current HTTP endpoint accepts JPEG content only.'
        ]
      },
      {
        title: '2. Request Overview',
        kind: 'table',
        columns: ['Field', 'Value', 'Description'],
        rows: [
          ['Endpoint', ctx.uploadEndpoint, 'Fixed upload endpoint'],
          ['Method', 'POST', 'Always POST'],
          ['Content-Type', 'multipart/form-data', 'Standard multipart upload'],
          ['Auth Header', ctx.uploadToken ? `X-Upload-Token: ${ctx.uploadToken}` : 'X-Upload-Token: <enabled_user_httpKey>', 'Must match an enabled user HTTP key'],
          ['Accepted Field', 'file | image', 'Use file by default, image is an alias']
        ]
      },
      {
        title: '3. Multipart Fields',
        kind: 'table',
        columns: ['Field', 'Type', 'Required', 'Rule'],
        rows: [
          ['file', 'multipart file', 'yes', 'Primary upload field'],
          ['image', 'multipart file', 'no', 'Compatibility alias of file'],
          ['filename', 'string', 'provided by multipart', 'Normalized by the device and used for status/log display only']
        ]
      },
      {
        title: '4. Validation and Limits',
        kind: 'table',
        columns: ['Item', 'Rule', 'Current Value'],
        rows: [
          ['Max request body', 'HTTP body size limit', maxBody],
          ['Max width', 'Decoded width must not exceed this limit', String(ctx.maxImageWidth)],
          ['Max height', 'Decoded height must not exceed this limit', String(ctx.maxImageHeight)],
          ['Max pixels', 'width * height must not exceed this limit', String(ctx.maxImagePixels)],
          ['Extension check', 'Checks .jpg/.jpeg when enabled', ctx.requireJpegExtension ? 'enabled' : 'disabled'],
          ['MIME check', 'Checks image/jpeg when enabled', ctx.requireJpegMime ? 'enabled' : 'disabled'],
          ['Accepted image format', 'Final device-side format validation', 'baseline JPEG only']
        ]
      },
      {
        title: '5. Response Schema',
        kind: 'table',
        columns: ['Field', 'Type', 'Description'],
        rows: [
          ['ok', 'boolean', 'Processing result'],
          ['message', 'string', 'Primary result text'],
          ['hint', 'string', 'Optional extra hint'],
          ['stage', 'string', 'Processing stage, such as request/auth/receiving/validate/decode/complete'],
          ['bytes', 'number', 'Processed image bytes'],
          ['fileName', 'string', 'Normalized file name recorded by the server'],
          ['validateMs', 'number', 'Validation time in milliseconds'],
          ['renderMs', 'number', 'Render time in milliseconds'],
          ['totalMs', 'number', 'End-to-end time in milliseconds']
        ]
      },
      {
        title: '6. Flow',
        kind: 'steps',
        items: [
          'The client sends one multipart/form-data POST request.',
          'The device performs authentication, receives the body, validates the image, and renders it.',
          'The device returns a JSON response. The client should act on ok/message/hint/stage.',
          'When the upload fails, the device shows the error directly on screen.'
        ]
      }
    ]
  }
}

export function buildTcpGuide(locale, ctx) {
  const isZh = locale === 'zh'
  if (isZh) {
    return {
      title: 'TCP 协议',
      summary: 'TCP 推流接口基于长连接二进制协议。每个请求帧使用固定 36-byte 请求头，每个响应帧使用固定 44-byte ACK 头。',
      sections: [
        {
          title: '1. 范围与目的',
          kind: 'list',
          items: [
            '本文档定义设备 TCP 推流协议的帧结构、字段编码、消息类型、时序与错误处理。',
            '本协议运行在可靠的面向连接传输层之上，即 TCP。',
            '实现方 MUST 先完整读取 ACK，再发送下一帧。'
          ]
        },
        {
          title: '2. 术语与约定',
          kind: 'list',
          items: [
            '所有多字节整数字段均使用 little-endian。',
            '字符串字段使用 UTF-8 编码，且不包含 \\0 终止符，长度由显式长度字段给出。',
            `协议版本为 ${ctx.tcpProtocol || 'ESP32MON/3-JSONACK'}。`,
            `低优先级策略当前为 ${ctx.lowerPriorityModeLabel}，优先级相同时以最新活跃会话为准。`
          ]
        },
        {
          title: '3. 连接参数',
          kind: 'table',
          columns: ['字段', '值', '说明'],
          rows: [
            ['Endpoint', ctx.tcpEndpoint, 'TCP 长连接地址'],
            ['Request Magic', 'EMF3', '请求头魔数'],
            ['Response Magic', 'EMA3', 'ACK 头魔数'],
            ['Request Header Size', String(ctx.tcpRequestHeaderBytes || 36), '固定长度'],
            ['Response Header Size', String(ctx.tcpResponseHeaderBytes || 44), '固定长度'],
            ['Token Rule', '<enabled_user_tcpKey>', '匹配已启用用户的 TCP Key']
          ]
        },
        {
          title: '4. 请求帧结构',
          kind: 'block',
          content:
            'Request Header (36 bytes)\n\n' +
            '| 00-03 | 04 | 05 | 06 | 07 | 08-09 | 10-13 | 14-17 | 18-19 | 20-21 | 22-23 | 24-25 | 26-27 | 28-35 |\n' +
            '| magic | ver | hs | op | cc | flags |   seq | payload | width | height | palette | token | fname | reserved |\n\n' +
            'Request Frame = RequestHeader(36) + TokenBytes[token_len] + FileNameBytes[file_name_len] + Payload[payload_len]'
        },
        {
          title: '5. 请求头字段定义',
          kind: 'table',
          columns: ['字段名', '偏移', '长度', '类型', '说明'],
          rows: [
            ['magic', '0', '4', 'char[4]', '固定 ASCII EMF3'],
            ['version', '4', '1', 'uint8', '固定为 3'],
            ['header_size', '5', '1', 'uint8', '固定为 36'],
            ['opcode', '6', '1', 'uint8', '1=push_frame, 2=ping_status, 3=clear_image, 4=repaint_image, 5=query_availability'],
            ['codec', '7', '1', 'uint8', '1=jpeg, 2=rgb565le, 3=rgb565le_rle, 4=index8_rle；控制帧必须为 0'],
            ['flags', '8', '2', 'uint16', '当前未使用，发送方 MUST 填 0'],
            ['seq', '10', '4', 'uint32', '客户端序号，ACK MUST 原样回显'],
            ['payload_len', '14', '4', 'uint32', '后续 Payload 字节数'],
            ['width', '18', '2', 'uint16', 'jpeg 为 0，像素格式必须填写实际宽度'],
            ['height', '20', '2', 'uint16', 'jpeg 为 0，像素格式必须填写实际高度'],
            ['palette_count', '22', '2', 'uint16', '仅 index8_rle 使用，其余 MUST 为 0'],
            ['token_len', '24', '2', 'uint16', '后续 TokenBytes 长度'],
            ['file_name_len', '26', '2', 'uint16', '后续 FileNameBytes 长度，可为 0'],
            ['reserved', '28', '8', 'bytes[8]', '发送方 MUST 填 0，接收方 MUST 忽略']
          ]
        },
        {
          title: '6. 帧类型与载荷格式',
          kind: 'table',
          columns: ['opcode', 'codec', '名称', 'Payload 规则'],
          rows: [
            ['1', '1', 'push_frame/jpeg', 'width=0, height=0, palette_count=0, payload=baseline JPEG bytes'],
            ['1', '2', 'push_frame/rgb565le', 'payload_len MUST 等于 width*height*2'],
            ['1', '3', 'push_frame/rgb565le_rle', 'payload = repeat(run_length_le:uint16, pixel_rgb565le:uint16)，总像素数 MUST 等于 width*height'],
            ['1', '4', 'push_frame/index8_rle', 'payload = palette_rgb565le[palette_count*2] + repeat(run_length_le:uint16, palette_index:uint8)'],
            ['2', '0', 'ping_status', 'payload_len=0, width=0, height=0, palette_count=0'],
            ['3', '0', 'clear_image', 'payload_len=0, width=0, height=0, palette_count=0'],
            ['4', '0', 'repaint_image', 'payload_len=0, width=0, height=0, palette_count=0'],
            ['5', '0', 'query_availability', 'payload_len=0, width=0, height=0, palette_count=0']
          ]
        },
        {
          title: '7. ACK 帧结构',
          kind: 'block',
          content:
            'ACK Header (44 bytes)\n\n' +
            '| 00-03 | 04 | 05 | 06 | 07 | 08-09 | 10-13 | 14-15 | 16-17 | 18-21 | 22-25 | 26-29 | 30-33 | 34-37 | 38-43 |\n' +
            '| magic | ver | hs | op | cc | status |   seq | width | height | frame_b | body_l | val_ms | rnd_ms | ttl_ms | reserved |\n\n' +
            'ACK Frame = AckHeader(44) + AckBody[body_len]'
        },
        {
          title: '8. ACK 头字段定义',
          kind: 'table',
          columns: ['字段名', '偏移', '长度', '类型', '说明'],
          rows: [
            ['magic', '0', '4', 'char[4]', '固定 ASCII EMA3'],
            ['version', '4', '1', 'uint8', '固定为 3'],
            ['header_size', '5', '1', 'uint8', '固定为 44'],
            ['opcode', '6', '1', 'uint8', '原样回显对应请求 opcode'],
            ['codec', '7', '1', 'uint8', '原样回显对应请求 codec'],
            ['status_code', '8', '2', 'uint16', '处理状态码'],
            ['seq', '10', '4', 'uint32', '原样回显请求 seq'],
            ['width', '14', '2', 'uint16', '成功渲染后的宽度，控制帧通常为 0'],
            ['height', '16', '2', 'uint16', '成功渲染后的高度，控制帧通常为 0'],
            ['frame_payload_bytes', '18', '4', 'uint32', '对应请求 payload_len'],
            ['body_len', '22', '4', 'uint32', '后续 ACK Body 字节数'],
            ['validate_ms', '26', '4', 'uint32', '校验耗时，控制帧通常为 0'],
            ['render_ms', '30', '4', 'uint32', '渲染耗时，控制帧通常为 0'],
            ['total_ms', '34', '4', 'uint32', '总耗时，控制帧通常为 0'],
            ['reserved', '38', '6', 'bytes[6]', '当前为 0，客户端 MUST 忽略']
          ]
        },
        {
          title: '9. ACK Body 定义',
          kind: 'table',
          columns: ['场景', 'JSON 结构', '说明'],
          rows: [
            ['push_frame', '{ok, code, stage, message, hint}', '图片上传/渲染结果'],
            ['clear_image', '{ok, code, stage, message, hint}', '清空结果'],
            ['repaint_image', '{ok, code, stage, message, hint}', '重绘结果'],
            ['ping_status', 'same_as_http_get_api_status_json', '内容与 HTTP GET /api/status 完全一致'],
            ['query_availability', '{available, canRender, shouldSendFrame, queryRecommended, userPriority, highestPriority, onlineClients, lowerPriorityMode, reason, activeUser, activeSessionId, activePriority}', '用于发送前探测当前会话是否可渲染']
          ]
        },
        {
          title: '10. 状态机与时序',
          kind: 'steps',
          items: [
            '客户端建立 TCP 连接后 MAY 先发送 query_availability。',
            '当 query_availability.available=true 且 shouldSendFrame=true 时，客户端发送下一帧最稳妥。',
            '每个请求帧发送完成后，客户端 MUST 先完整读取 44-byte ACK header。',
            '客户端 MUST 再按 body_len 精确读取 ACK body。',
            '客户端 MUST 在完整消费上一帧 ACK 后，才能发送下一帧。',
            '同一时刻仅一个最高优先级会话可真正渲染。'
          ]
        },
        {
          title: '11. 错误处理与兼容性',
          kind: 'list',
          items: [
            '当 magic、version、header_size、opcode、codec 或长度字段不合法时，服务端返回错误 ACK，并可能直接关闭连接。',
            '控制帧若携带 payload 或非 0 codec，服务端 MUST 拒绝。',
            '未知 opcode MUST 被拒绝。',
            '客户端 MUST 使用 ACK 头中的固定偏移解析 seq；seq 的偏移固定为 10。'
          ]
        }
      ]
    }
  }

  return {
    title: 'TCP Protocol',
    summary: 'The TCP streaming interface uses a persistent binary protocol. Each request frame has a fixed 36-byte header and each response uses a fixed 44-byte ACK header.',
    sections: [
      {
        title: '1. Scope',
        kind: 'list',
        items: [
          'This document defines the TCP frame layout, field encoding, message types, timing, and error handling.',
          'The protocol runs on a reliable connection-oriented transport, i.e. TCP.',
          'Implementations MUST consume the full ACK before sending the next frame.'
        ]
      },
      {
        title: '2. Conventions',
        kind: 'list',
        items: [
          'All multi-byte integer fields use little-endian encoding.',
          'String fields use UTF-8 without a trailing \\0. Length is carried by an explicit field.',
          `The current protocol version is ${ctx.tcpProtocol || 'ESP32MON/3-JSONACK'}.`,
          `The current lower-priority policy is ${ctx.lowerPriorityModeLabel}. Ties are resolved by most recent active session.`
        ]
      },
      {
        title: '3. Connection Parameters',
        kind: 'table',
        columns: ['Field', 'Value', 'Description'],
        rows: [
          ['Endpoint', ctx.tcpEndpoint, 'Persistent TCP stream endpoint'],
          ['Request Magic', 'EMF3', 'Request header magic'],
          ['Response Magic', 'EMA3', 'ACK header magic'],
          ['Request Header Size', String(ctx.tcpRequestHeaderBytes || 36), 'Fixed size'],
          ['Response Header Size', String(ctx.tcpResponseHeaderBytes || 44), 'Fixed size'],
          ['Token Rule', '<enabled_user_tcpKey>', 'Must match an enabled TCP user key']
        ]
      },
      {
        title: '4. Request Frame Layout',
        kind: 'block',
        content:
          'Request Header (36 bytes)\n\n' +
          '| 00-03 | 04 | 05 | 06 | 07 | 08-09 | 10-13 | 14-17 | 18-19 | 20-21 | 22-23 | 24-25 | 26-27 | 28-35 |\n' +
          '| magic | ver | hs | op | cc | flags |   seq | payload | width | height | palette | token | fname | reserved |\n\n' +
          'Request Frame = RequestHeader(36) + TokenBytes[token_len] + FileNameBytes[file_name_len] + Payload[payload_len]'
      },
      {
        title: '5. Request Header Fields',
        kind: 'table',
        columns: ['Field', 'Offset', 'Length', 'Type', 'Description'],
        rows: [
          ['magic', '0', '4', 'char[4]', 'ASCII EMF3'],
          ['version', '4', '1', 'uint8', 'Fixed to 3'],
          ['header_size', '5', '1', 'uint8', 'Fixed to 36'],
          ['opcode', '6', '1', 'uint8', '1=push_frame, 2=ping_status, 3=clear_image, 4=repaint_image, 5=query_availability'],
          ['codec', '7', '1', 'uint8', '1=jpeg, 2=rgb565le, 3=rgb565le_rle, 4=index8_rle; control frames MUST use 0'],
          ['flags', '8', '2', 'uint16', 'Currently unused, sender MUST set to 0'],
          ['seq', '10', '4', 'uint32', 'Client sequence number, echoed back by ACK'],
          ['payload_len', '14', '4', 'uint32', 'Payload byte length'],
          ['width', '18', '2', 'uint16', 'JPEG uses 0, raw pixel formats MUST carry width'],
          ['height', '20', '2', 'uint16', 'JPEG uses 0, raw pixel formats MUST carry height'],
          ['palette_count', '22', '2', 'uint16', 'Used only by index8_rle, otherwise MUST be 0'],
          ['token_len', '24', '2', 'uint16', 'Length of TokenBytes'],
          ['file_name_len', '26', '2', 'uint16', 'Length of FileNameBytes, may be 0'],
          ['reserved', '28', '8', 'bytes[8]', 'Sender MUST set to 0, receiver MUST ignore']
        ]
      },
      {
        title: '6. Frame Types and Payloads',
        kind: 'table',
        columns: ['opcode', 'codec', 'Name', 'Payload Rule'],
        rows: [
          ['1', '1', 'push_frame/jpeg', 'width=0, height=0, palette_count=0, payload=baseline JPEG bytes'],
          ['1', '2', 'push_frame/rgb565le', 'payload_len MUST equal width*height*2'],
          ['1', '3', 'push_frame/rgb565le_rle', 'payload = repeat(run_length_le:uint16, pixel_rgb565le:uint16), total decoded pixels MUST equal width*height'],
          ['1', '4', 'push_frame/index8_rle', 'payload = palette_rgb565le[palette_count*2] + repeat(run_length_le:uint16, palette_index:uint8)'],
          ['2', '0', 'ping_status', 'payload_len=0, width=0, height=0, palette_count=0'],
          ['3', '0', 'clear_image', 'payload_len=0, width=0, height=0, palette_count=0'],
          ['4', '0', 'repaint_image', 'payload_len=0, width=0, height=0, palette_count=0'],
          ['5', '0', 'query_availability', 'payload_len=0, width=0, height=0, palette_count=0']
        ]
      },
      {
        title: '7. ACK Frame Layout',
        kind: 'block',
        content:
          'ACK Header (44 bytes)\n\n' +
          '| 00-03 | 04 | 05 | 06 | 07 | 08-09 | 10-13 | 14-15 | 16-17 | 18-21 | 22-25 | 26-29 | 30-33 | 34-37 | 38-43 |\n' +
          '| magic | ver | hs | op | cc | status |   seq | width | height | frame_b | body_l | val_ms | rnd_ms | ttl_ms | reserved |\n\n' +
          'ACK Frame = AckHeader(44) + AckBody[body_len]'
      },
      {
        title: '8. ACK Header Fields',
        kind: 'table',
        columns: ['Field', 'Offset', 'Length', 'Type', 'Description'],
        rows: [
          ['magic', '0', '4', 'char[4]', 'ASCII EMA3'],
          ['version', '4', '1', 'uint8', 'Fixed to 3'],
          ['header_size', '5', '1', 'uint8', 'Fixed to 44'],
          ['opcode', '6', '1', 'uint8', 'Echoed request opcode'],
          ['codec', '7', '1', 'uint8', 'Echoed request codec'],
          ['status_code', '8', '2', 'uint16', 'Processing status code'],
          ['seq', '10', '4', 'uint32', 'Echoed request sequence number'],
          ['width', '14', '2', 'uint16', 'Rendered width, usually 0 for control frames'],
          ['height', '16', '2', 'uint16', 'Rendered height, usually 0 for control frames'],
          ['frame_payload_bytes', '18', '4', 'uint32', 'Echoed request payload_len'],
          ['body_len', '22', '4', 'uint32', 'ACK body byte length'],
          ['validate_ms', '26', '4', 'uint32', 'Validation time in ms, usually 0 for control frames'],
          ['render_ms', '30', '4', 'uint32', 'Render time in ms, usually 0 for control frames'],
          ['total_ms', '34', '4', 'uint32', 'End-to-end time in ms, usually 0 for control frames'],
          ['reserved', '38', '6', 'bytes[6]', 'Currently 0, clients MUST ignore']
        ]
      },
      {
        title: '9. ACK Body',
        kind: 'table',
        columns: ['Case', 'JSON Shape', 'Description'],
        rows: [
          ['push_frame', '{ok, code, stage, message, hint}', 'Image upload and render result'],
          ['clear_image', '{ok, code, stage, message, hint}', 'Clear result'],
          ['repaint_image', '{ok, code, stage, message, hint}', 'Repaint result'],
          ['ping_status', 'same_as_http_get_api_status_json', 'Exactly the same payload as HTTP GET /api/status'],
          ['query_availability', '{available, canRender, shouldSendFrame, queryRecommended, userPriority, highestPriority, onlineClients, lowerPriorityMode, reason, activeUser, activeSessionId, activePriority}', 'Pre-flight render availability query']
        ]
      },
      {
        title: '10. State Machine and Timing',
        kind: 'steps',
        items: [
          'The client MAY send query_availability right after opening the TCP connection.',
          'Sending the next frame is safest when query_availability.available=true and shouldSendFrame=true.',
          'After sending a request frame, the client MUST read the complete 44-byte ACK header first.',
          'The client MUST then read exactly body_len bytes for the ACK body.',
          'The client MUST NOT send the next frame until the previous ACK has been fully consumed.',
          'Only one highest-priority session can render at a time.'
        ]
      },
      {
        title: '11. Error Handling',
        kind: 'list',
        items: [
          'If magic, version, header_size, opcode, codec, or length fields are invalid, the device returns an error ACK and may close the connection.',
          'Control frames carrying payload data or non-zero codec values MUST be rejected.',
          'Unknown opcodes MUST be rejected.',
          'Clients MUST parse seq from offset 10 in the ACK header.'
        ]
      }
    ]
  }
}
