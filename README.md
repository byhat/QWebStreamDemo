# QWebStream

A Qt6 module that streams a `QQuickWindow` to browsers over WebRTC and feeds
browser input back into the window. Mouse, wheel and keyboard events from a
browser tab arrive as ordinary Qt input events — QML cannot tell them from
local input. No WASM, no WebSocket server, no VNC: after a short HTTP
handshake (SDP/ICE) video travels over SRTP and input over the datachannel.

![The Qt window and its browser view](docs/app-shot.png)
![The browser player](docs/browser-shot.png)

```mermaid
flowchart LR
    subgraph app [Qt application]
        W[QQuickWindow<br>grabWindow ~25 fps]
        P[appsrc - videoconvert - vp8enc - rtpvp8pay - webrtcbin<br>one pipeline per viewer]
        S[HTTP signaling server<br>QTcpServer / QSslServer]
        I[synthetic QMouseEvent / QWheelEvent / QKeyEvent]
        W --> P
        S --> P
        P -. datachannel .-> I
        I --> W
    end
    B[Browser<br>video + RTCPeerConnection + DataChannel]
    S -. SDP/ICE handshake .-> B
    P == SRTP video ==> B
    B == JSON input ==> P
```

## Integration

```cpp
#include "WebStreamer.h"

QQmlApplicationEngine engine;
// ... after engine.load(), once the root window exists:
WebStreamer streamer; // declared after the engine: destroyed before it,
                      // so the capture target window is still alive on shutdown
engine.rootContext()->setContextProperty("webStream", &streamer);
streamer.attach(qobject_cast<QQuickWindow *>(root));
streamer.start(8080);          // tries up to 16 consecutive ports
```

`WebStreamer` is a plain `QObject` with properties for the UI. The
implementation hides behind a fast pimpl (placement-`new`ed buffer, no heap
allocation), so the header carries no GStreamer or Qt Network types.

| property | meaning |
|---|---|
| `state` | `idle` / `waiting` / `negotiating` / `streaming` / `unavailable` / `error: ...` |
| `fps` | frames captured during the last second |
| `url` | where to point the browser (empty until `start()` succeeds) |
| `peerConnected` | true once at least one viewer has ICE connected |
| `streamingEnabled` | master switch: `false` stops the server and all sessions, `true` restarts on the remembered port |

`state` is the reporting channel; on top of it the module prints only
diagnostics through Qt's logging categories — the browser URL on start
(`qInfo`) and GStreamer failures/warnings (`qWarning`).

Consuming from another project: `add_subdirectory(<QWebStreamDemo>/src)`
is self-contained (it sets AUTOMOC/AUTORCC itself and needs none of the
demo's top-level settings). On Android GStreamer is never probed and the
no-op stub is built, so `state` reports `unavailable` — QML can hide the
streaming UI with `visible: webStream.state !== "unavailable"`.

## HTTPS with a self-signed certificate

Signaling and the player page can be served over TLS. Any PEM pair works —
a self-signed certificate is the typical case; the browser shows a warning
that is accepted once.

```cpp
streamer.setTlsFiles("cert.pem", "key.pem"); // empty pair = back to HTTP
streamer.start(8080);                       // url becomes https://...
```

The call is compiled in via the `WEBSTREAM_TLS` CMake option (default `ON`,
probed at configure time — a Qt without SSL compiles the feature out and
the call reports an error through `state`). Video itself is always SRTP
regardless; TLS only protects the handshake and the page.

## How it works

- **Video out**: `QQuickWindow::grabWindow()` at ~25 fps in the GUI thread
  (renders the scene into an FBO — Wayland-safe, works offscreen), then a
  per-viewer `appsrc → videoconvert → vp8enc → rtpvp8pay → webrtcbin`
  pipeline. One shared captured frame, one encoder per viewer: a slow viewer
  only slows itself down (`appsrc block=true` parks that viewer's feeder
  thread). Stream resolution follows the physical window size
  (`devicePixelRatio` included) and keeps following window resizes: each
  feeder retargets its `appsrc` caps on the fly, and since resolution is not
  part of the RTP caps no renegotiation is needed — vp8enc reconfigures and
  starts the new size with a keyframe. The VP8 payload type is parsed from
  the browser's offer (Chromium VP8=96, Firefox VP8=120 — hardcoding it
  makes webrtcbin answer `a=inactive`).
- **Input in**: the browser normalizes pointer/wheel/key events over the
  video to `[0..1]`, sends them as JSON over the datachannel; the app maps
  them back to window coordinates and calls `QCoreApplication::sendEvent()`
  with synthetic `QMouseEvent` / `QWheelEvent` / `QKeyEvent`. A double click
  is delivered as Press + DblClick (the DblClick point state is Stationary,
  i.e. an update — without the preceding press QQuickDeliveryAgent drops
  it and word selection never starts). Several viewers drive the same
  window; there is no input arbitration, by design.
- **Signaling**: a plain `QTcpServer` inside the app — `POST /offer` (SDP
  offer in, answer + session id out), `POST /ice`, `GET /ice` (trickle, per
  session id). After the handshake nothing goes over HTTP.

## Example

`example/` is a complete application: a demo `AppCore` class (two-way
`Q_PROPERTY` bindings, `Q_INVOKABLE` methods) plus a UI that exercises every
input path — buttons, slider, text field with double-click word selection,
drag, wheel, a 40-row ScrollView. The status bar carries the stream controls:
a **streaming** checkbox (stops/starts the server), a **port** spinbox and an
**https** checkbox (served with the embedded demo certificate; `--tls
cert.pem key.pem` replaces it with your own pair). Everything is drivable
from the browser — including the controls themselves.

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/example/webstream-example        # port 8080 by default
./build/example/webstream-example 9090   # ...or another port
```

Open the URL shown in the status bar (a LAN address is picked too, so a
phone on the same network works).

## Dependencies

GStreamer **1.24+** with the WebRTC stack (`webrtcbin` from plugins-bad,
libnice, libsrtp). The public header carries no GStreamer types: when the
libraries are missing at configure time, CMake builds a no-op stub instead,
the application links and runs unchanged, and `state` reports `unavailable`.
`-DWEBSTREAM=OFF` skips the feature entirely.

### Linux (Debian/Ubuntu package names)

```bash
sudo apt install libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
     libgstreamer-plugins-bad1.0-dev libnice-dev libsrtp2-dev
```

Runtime additionally needs the matching plugin packages
(`gstreamer1.0-plugins-base`, `-good`, `-bad`, `libnice10` etc.) — a desktop
install already has them.

### Windows

Install the official GStreamer runtime — the **complete** flavour, matching
the toolchain: `mingw_x86_64` for MinGW builds, `msvc_x86_64` for MSVC.
CMake finds it via pkg-config (if available) or the installer's
`GSTREAMER_1_0_ROOT_MINGW_X86_64` env var / the default `C:/gstreamer/1.0/`
layout. For deployment: ship the GStreamer `bin/` DLLs next to the exe (or
keep GStreamer installed on the target machine) — `webrtcbin` also loads
its protocol plugins from `lib/gstreamer-1.0/` at runtime, so a plain
`windeployqt` pass is not enough.

## Memory

Valgrind-verified (`--leak-check=full`, one full session: connect → video →
tab closed → teardown): **0 bytes definitely/indirectly lost from the module
code.** All GStreamer handles are RAII (`std::unique_ptr` with
`gst_object_unref` / `gst_promise_unref` /
`gst_webrtc_session_description_free` / `g_free` / `g_error_free`
deleters), ownership transfers happen through `release()`, and session
teardown joins its feeder thread before the element handles die. The
~130 KB per session that remains is allocated entirely inside
libgstreamer/webrtcbin (bus messages from the NULL-state transition, SCTP
and ICE internals) — an upstream webrtcbin teardown gap that neither
bus-handler ordering nor the `close` action signal changes; a WebStreamer
frame in an allocation stack is a regression.

## Limitations

- `grabWindow()` renders into an FBO: ~25 fps and some CPU per viewer.
  For production-grade capture look at DMA-BUF export and hardware
  encoders (VA-API/NVENC), or at `webrtcsink` from gst-plugins-rs.
- Behind NAT or on the internet you need STUN/TURN: the player ships with
  `iceServers: []` (LAN only). Production signaling would use a WebSocket
  server instead of HTTP polling.
- Every viewer drives the same window: a real remote desktop needs session
  isolation.
- The self-signed demo certificate in `example/certs/` is for experiments
  only; generate your own pair (the CN must match the host you open).

## Files

| file | contents |
|---|---|
| `src/WebStreamer.h` | public facade: properties, `attach`/`start`/`setTlsFiles` |
| `src/WebStreamer.cpp` | implementation (fast pimpl: all GStreamer state is inside) |
| `src/WebStreamerStub.cpp` | no-op implementation when GStreamer is missing |
| `src/www/index.html` | the player page served to browsers |
| `example/` | complete demo: AppCore (C++ in QML) + the streamed UI |
| `docs/` | screenshots of the window and its browser view |
