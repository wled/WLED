# Sendspin AsyncWebSocket Transport

This directory contains a replacement WebSocket **server transport** for the
[sendspin-cpp](https://github.com/Sendspin/sendspin-cpp) library, built on WLED's
existing ESPAsyncWebServer stack. It replaces the library's stock ESP-IDF
`esp_http_server` (httpd) transport when the usermod is built into WLED.

## Why the stock transport doesn't work in WLED

Sendspin clients *host* a WebSocket server; Sendspin servers (e.g. Music
Assistant) discover them via mDNS (`_sendspin._tcp`) and dial
`ws://<device>/sendspin`. sendspin-cpp's ESP transport implements that endpoint
with ESP-IDF's httpd component.

The prebuilt Arduino core WLED uses (Tasmota Arduino Core 3.3.8, IDF
`release/v5.5`) is compiled with a Kconfig combination that makes httpd unable
to serve WebSockets at all:

1. **`CONFIG_MBEDTLS_SHA1_C` is unset** — httpd's WebSocket handshake needs
   SHA-1 for the `Sec-WebSocket-Accept` key. With SHA-1 compiled out of
   mbedTLS, `httpd_ws_respond_server_handshake()` is compiled to
   `return ESP_FAIL`, so **every** upgrade request fails. (Verified: no
   `mbedtls_sha1_*` symbols exist in the core's `libmbedcrypto.a`.)
2. **`CONFIG_HTTPD_WS_POST_HANDSHAKE_CB_SUPPORT` is unset** — even if the
   handshake worked, the transport's connection-established callback would
   never fire.

These are baked into the prebuilt core libraries and cannot be fixed from
WLED's build flags. WLED's own `/ws` endpoint is unaffected because it uses
ESPAsyncWebServer, which does its handshake with Arduino's `SHA1Builder`.

Rather than shipping a second, broken HTTP server, this transport routes
Sendspin through the async web server WLED already runs — fixing the
handshake *and* removing the entire httpd component from the binary
(≈25.7 KB smaller .bin, no 4.6 KB httpd task stack, no httpd discard buffer,
fewer lwIP sockets).

## How it is swapped in

The upstream library checkout is never modified. The usermod's pre-build
script `sendspin_patch.py` performs the swap when it generates sendspin-cpp's
PlatformIO manifest:

- drops `src/esp/ws_server.cpp` and `src/esp/server_connection.cpp` from the
  source list and appends `src/esp_async/ws_server.cpp` and
  `src/esp_async/server_connection.cpp` instead;
- copies the files from this directory into `lib/src/esp_async/`;
- puts `-I<...>/src/esp_async` on the include path **before**
  `-I<...>/src/esp`, so the library's own `#include "ws_server.h"` (in
  `connection_manager.cpp`) resolves to the async transport's header;
- adds include dirs for `ESPAsyncWebServerWLED` and `AsyncTCP`.

`library.json` excludes `async_transport/` from the usermod library build so
these files are compiled exactly once, inside sendspin-cpp.

## Architecture

```
Music Assistant ──ws://device:80/sendspin──► AsyncWebSocket "/sendspin"
                                                   │  (WLED's web server, or a
                                                   │   dedicated one on another port)
                                             on_ws_event()          [async_tcp task]
                                                   │
                                   SendspinWsServer (session registry)
                                                   │
                                   SendspinServerConnection (per client,
                                   addressed by AsyncWebSocket client id)
                                                   │
                                   sendspin-cpp SendspinConnection base
                                   (Noise handshake, framing, timing)
```

- **`wled_transport_api.h`** — one dependency-free entry point,
  `sendspin_wled_set_websocket(AsyncWebSocket*)`, so the usermod can hand the
  shared `AsyncWebSocket` instance to the transport without needing the
  library's include paths.
- **`ws_server.{h,cpp}`** — `SendspinWsServer`, API-compatible with the class
  `connection_manager.cpp` expects (`start`/`stop`/`tick`/
  `set_new_connection_callback`/…). A permanent capture-free `onEvent`
  handler (registered once by `sendspin_wled_set_websocket()`) routes events
  to the active server instance; the instance keeps a small registry mapping
  client ids to live connections (guarded by a leaf mutex). Port/ctrl-port/
  discard-capacity setters are no-ops: listening is owned by the web server.
- **`server_connection.{h,cpp}`** — `SendspinServerConnection`, modeled on the
  library's host (IXWebSocket) transport. Outbound frames go through the
  by-id send API (`ws->binary(id, …)`/`ws->text(id, …)`).

### Threading model

ESPAsyncWebServer delivers all WebSocket events on the `async_tcp` task, while
sendspin-cpp runs its own task. Two rules keep this safe:

- The transport never stores the `AsyncWebSocketClient*` (it can be freed by
  `async_tcp` at any time). All sends address the client **by id** — the same
  cross-task pattern WLED itself uses for `/ws`. A send to an id that is gone
  is a silent no-op inside the library fork.
- The session registry mutex is a leaf lock: it is never held while calling
  into sendspin-cpp or ESPAsyncWebServer, so lock-ordering deadlocks are not
  possible.

### Lazy client lifecycle

The SendspinClient's buffers and tasks cost ~70 KB of heap, so the usermod
only keeps the client alive while a server is actually around. The
transport makes that invisible to the dialing server:

- While no `SendspinWsServer` is active, the permanent handler **holds** an
  upgraded connection in a pending list instead of serving it. Nothing is
  lost by waiting: the device sends the first Noise handshake message, so a
  conforming server just sits on the open socket.
- The usermod polls `sendspin_wled_connection_count()` from `loop()`; when
  it turns non-zero with no client, it creates and starts one. The
  transport's `start()` then **adopts** the held connections and delivers
  them, so the handshake proceeds on the original socket — no reconnect.
- When the count stays zero for an idle period, the usermod destroys the
  client again; the endpoint and mDNS advert remain, and the next server
  that dials re-creates it. `sendspin_wled_set_accepting(false)` (the
  disabled state) closes held connections and refuses new ones.

Because the handler is a free function with no captures, destroying the
client (and with it the `SendspinWsServer`) leaves no dangling callback on
the `AsyncWebSocket`.

### Inbound data

ESPAsyncWebServer hands frames to the event handler in chunks described by
`AwsFrameInfo`. The transport maps those onto the library's inbound helpers:
a whole message arriving in a single chunk takes a fast path
(`begin_inbound_message` → copy → `end_inbound_message`), anything else goes
through the fragment path. One fork-specific subtlety: `AwsFrameInfo::opcode`
is non-zero exactly on the first frame of a message, while `message_opcode` /
`num` are only maintained on the partial-chunk path — the mapping therefore
derives "first/last/is-text" from `opcode`, `index`, `final` and `len` only.

### Backpressure and close behaviour

Sends check `queueIsFull()` first and report `NO_MEM` instead of dropping a
frame. This matters because Sendspin frames are Noise-encrypted with
sequential nonces: a silently dropped frame would desynchronize the cipher
state, so the library closes the connection instead — the server simply
reconnects. `disconnect(reason)` sends a goodbye and then queues a close, in
that order (best-effort: under heavy backpressure the close control frame can
overtake a not-yet-started goodbye, which is acceptable). A refused or closed
connection stays registered until the DISCONNECT event so late events cannot
touch a freed object.

## Port selection

The usermod setting `websocketPort` (default **80**) controls where the
endpoint lives:

- **Port 80** — the `/sendspin` handler is attached to WLED's own web server.
  No extra listener, task or server object; overhead is one handler in the
  server's handler chain.
- **Any other port** (e.g. Sendspin recommended 8928) — a dedicated `AsyncWebServer` is created on
  that port, serving only `/sendspin`. Still no extra FreeRTOS task (all
  async servers share the `async_tcp` task), just an additional listening
  socket and server object. This is intended for Sendspin servers
  that cannot dial port 80.

The mDNS advertisement follows the configured port, so discovery works either
way. The setting is applied at boot.

## Verification status

Tested on ESP32 against Music Assistant 2.10.14: mDNS discovery, WebSocket
upgrade, Noise handshake, admission and visualizer streaming to the LEDs all
work. Concurrent-server arbitration was exercised with a second (aiosendspin)
server, which was correctly rejected with `CONCURRENT_ATTEMPT` while MA held
the admitted slot.

---
*This transport and document were written with AI assistance (Claude Fable 5,
Claude Code) and reviewed by Aircoookie.*
