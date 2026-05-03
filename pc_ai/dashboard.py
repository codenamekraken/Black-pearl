import json
import threading
from dataclasses import dataclass, field
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Any, Dict, Optional


HTML_PAGE = """<!doctype html>
<html>
<head>
  <meta charset="utf-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1" />
  <title>Reflex AI Dashboard</title>
  <style>
    body { margin: 0; font-family: Arial, sans-serif; background: #0f172a; color: #e2e8f0; }
    header { padding: 16px 20px; background: linear-gradient(90deg, #111827, #1e293b); border-bottom: 1px solid #334155; }
    h1 { margin: 0; font-size: 20px; }
    .wrap { display: grid; grid-template-columns: 2fr 1fr; gap: 16px; padding: 16px; }
    .card { background: #111827; border: 1px solid #334155; border-radius: 12px; padding: 14px; box-shadow: 0 10px 25px rgba(0,0,0,.25); }
    .grid { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 12px; }
    .k { color: #94a3b8; font-size: 12px; text-transform: uppercase; letter-spacing: .08em; }
    .v { font-size: 18px; font-weight: 700; margin-top: 4px; }
    img { width: 100%; border-radius: 10px; border: 1px solid #334155; background: #020617; }
    .status { padding: 10px 12px; border-radius: 999px; display: inline-block; font-weight: 700; }
    .ok { background: #064e3b; color: #86efac; }
    .warn { background: #78350f; color: #fdba74; }
    .bad { background: #7f1d1d; color: #fca5a5; }
    ul { margin: 8px 0 0 18px; }
    code { background: #0f172a; padding: 2px 6px; border-radius: 6px; }
    .small { color: #94a3b8; font-size: 13px; }
  </style>
</head>
<body>
  <header>
    <h1>Reflex Smart Wearable — Judge Dashboard</h1>
    <div class="small">ESP32-CAM feed + PC AI detection status + estimated distance</div>
  </header>
  <div style="background:#0f172a; padding:16px; border-bottom:1px solid #334155;">
    <div style="color:#e2e8f0; font-weight:700; margin-bottom:8px;">🔧 Connect ESP32-CAM</div>
    <div style="display:flex; gap:8px; align-items:center;">
      <input id="espIp" placeholder="Enter IP (e.g. 192.168.137.148)" style="flex:1; padding:8px; border-radius:6px; border:1px solid #334155; background:#111827; color:#e2e8f0;"/> 
      <button id="connectBtn" style="padding:8px 16px; background:#059669; color:white; border:none; border-radius:6px; font-weight:700; cursor:pointer;">Connect</button>
    </div>
  </div>
  <div class="wrap">
    <div class="card">
      <img id="stream" alt="ESP32-CAM stream" />
      <div class="small" style="margin-top:10px;">Live stream comes directly from the ESP32-CAM.</div>
    </div>
    <div class="card">
      <div id="conn" class="status warn">Connecting...</div>
      <div style="height:12px"></div>
      <div class="grid">
        <div><div class="k">Detected Object</div><div class="v" id="object">—</div></div>
        <div><div class="k">Confidence</div><div class="v" id="confidence">—</div></div>
        <div><div class="k">Grip Class</div><div class="v" id="grip">—</div></div>
        <div><div class="k">Distance</div><div class="v" id="distance">—</div></div>
        <div><div class="k">Size Score</div><div class="v" id="size">—</div></div>
        <div><div class="k">Last Command</div><div class="v" id="command">—</div></div>
      </div>
      <div style="height:12px"></div>
      <div class="k">🤖 Servo Control</div>
      <div style="display:grid; grid-template-columns: repeat(3, 1fr); gap:6px; margin-top:8px;">
        <button onclick="sendCmd('OPEN')" style="padding:6px; background:#3b82f6; color:white; border:none; border-radius:4px; cursor:pointer; font-size:12px; font-weight:700;">OPEN</button>
        <button onclick="sendCmd('GRAB_SMALL')" style="padding:6px; background:#f59e0b; color:white; border:none; border-radius:4px; cursor:pointer; font-size:12px; font-weight:700;">GRAB_S</button>
        <button onclick="sendCmd('GRAB_MEDIUM')" style="padding:6px; background:#f59e0b; color:white; border:none; border-radius:4px; cursor:pointer; font-size:12px; font-weight:700;">GRAB_M</button>
        <button onclick="sendCmd('GRAB_LARGE')" style="padding:6px; background:#ef4444; color:white; border:none; border-radius:4px; cursor:pointer; font-size:12px; font-weight:700;">GRAB_L</button>
        <button onclick="sendCmd('LEFT')" style="padding:6px; background:#8b5cf6; color:white; border:none; border-radius:4px; cursor:pointer; font-size:12px; font-weight:700;">LEFT</button>
        <button onclick="sendCmd('RIGHT')" style="padding:6px; background:#8b5cf6; color:white; border:none; border-radius:4px; cursor:pointer; font-size:12px; font-weight:700;">RIGHT</button>
        <button onclick="sendCmd('FORWARD')" style="padding:6px; background:#10b981; color:white; border:none; border-radius:4px; cursor:pointer; font-size:12px; font-weight:700;">FWD</button>
        <button onclick="sendCmd('REVERSE')" style="padding:6px; background:#10b981; color:white; border:none; border-radius:4px; cursor:pointer; font-size:12px; font-weight:700;">REV</button>
        <button onclick="sendCmd('STOP')" style="padding:6px; background:#6b7280; color:white; border:none; border-radius:4px; cursor:pointer; font-size:12px; font-weight:700;">STOP</button>
      </div>
      <div style="height:12px"></div>
      <div class="k">System Info</div>
      <ul>
        <li>ESP32 stream: <code id="streamUrl"></code></li>
        <li>HTTP base: <code id="httpBase"></code></li>
        <li>Voice trigger: <span id="voice">—</span></li>
        <li>AI state: <span id="aiState">—</span></li>
      </ul>
    </div>
  </div>
    <script>
    const stream = document.getElementById('stream');
    const connectBtn = document.getElementById('connectBtn');
    const espIp = document.getElementById('espIp');
    let httpBase = 'http://192.168.4.1';

    connectBtn.onclick = async () => {
      const ip = espIp.value.trim();
      if (!ip) return alert('Enter ESP32 IP address');
      const streamUrl = `http://${ip}/stream`;
      httpBase = `http://${ip}`;
      try {
        const r = await fetch('/api/set-stream', { 
          method: 'POST', 
          headers: { 'Content-Type': 'application/json' }, 
          body: JSON.stringify({ stream_url: streamUrl, http_base: httpBase }) 
        });
        if (r.ok) {
          alert(`Connected to ESP32 at ${ip}`);
        } else {
          alert('Failed to connect');
        }
      } catch (e) {
        alert('Error: ' + e);
      }
    };

    async function sendCmd(command) {
      try {
        const url = `${httpBase}/cmd?c=${encodeURIComponent(command)}`;
        const r = await fetch(url, { mode: 'no-cors' });
        console.log(`Sent command: ${command}`);
      } catch (e) {
        console.error(`Command error: ${e}`);
      }
    }

    async function refresh() {
      try {
        const r = await fetch('/api/status');
        const s = await r.json();
        httpBase = s.esp32_http_base || 'http://192.168.4.1';
        const useUrl = s.active_stream_url || s.esp32_stream_url;
        if (useUrl && stream.dataset.src !== useUrl) {
          stream.src = useUrl;
          stream.dataset.src = useUrl;
        }
        document.getElementById('streamUrl').textContent = s.esp32_stream_url || '';
        document.getElementById('httpBase').textContent = s.esp32_http_base || '';
        // show which URL is actually active (if different)
        if (s.active_stream_url) {
          document.getElementById('streamUrl').textContent += ' (active: ' + s.active_stream_url + ')';
        }
        document.getElementById('httpBase').textContent = s.esp32_http_base || '';
        document.getElementById('object').textContent = s.object || '—';
        document.getElementById('confidence').textContent = s.confidence ? s.confidence.toFixed(2) : '—';
        document.getElementById('grip').textContent = s.grip || '—';
        document.getElementById('distance').textContent = s.distance_cm ? s.distance_cm.toFixed(1) + ' cm' : '—';
        document.getElementById('size').textContent = s.size_score ? s.size_score.toFixed(3) : '—';
        document.getElementById('command').textContent = s.last_command || '—';
        document.getElementById('voice').textContent = s.voice_enabled ? 'Enabled' : 'Disabled';
        document.getElementById('aiState').textContent = s.ai_state || '—';
        const conn = document.getElementById('conn');
        if (s.camera_connected) {
          conn.className = 'status ok';
          conn.textContent = 'ESP32-CAM Connected';
        } else {
          conn.className = 'status bad';
          conn.textContent = 'No camera frame yet';
        }
      } catch (e) {
        const conn = document.getElementById('conn');
        conn.className = 'status bad';
        conn.textContent = 'Dashboard offline';
      }
    }
    setInterval(refresh, 1000);
    refresh();
  </script>
</body>
</html>
"""


@dataclass
class DashboardState:
  esp32_stream_url: str
  esp32_http_base: str
  voice_enabled: bool
  active_stream_url: str = ""
  ai_state: str = "READY"
  camera_connected: bool = False
  last_command: str = ""
  detection: Dict[str, Any] = field(default_factory=dict)
  _lock: threading.Lock = field(default_factory=threading.Lock, init=False, repr=False)

  def set_stream(self, stream_url: Optional[str], http_base: Optional[str] = None) -> None:
    with self._lock:
      if stream_url is not None:
        self.esp32_stream_url = stream_url
        # reflect runtime-selected stream immediately
        self.active_stream_url = stream_url or ""
      if http_base is not None:
        self.esp32_http_base = http_base

  def update_detection(self, det: Optional[Dict[str, Any]], camera_connected: bool, ai_state: Optional[str] = None, last_command: Optional[str] = None) -> None:
    with self._lock:
      self.camera_connected = camera_connected
      if ai_state is not None:
        self.ai_state = ai_state
      if last_command is not None:
        self.last_command = last_command
      self.detection = det or {}

  def snapshot(self) -> Dict[str, Any]:
    with self._lock:
      det = dict(self.detection)
      return {
        "esp32_stream_url": self.esp32_stream_url,
        "active_stream_url": self.active_stream_url,
        "esp32_http_base": self.esp32_http_base,
        "voice_enabled": self.voice_enabled,
        "ai_state": self.ai_state,
        "camera_connected": self.camera_connected,
        "last_command": self.last_command,
        "object": det.get("class_name", ""),
        "confidence": det.get("confidence", 0.0),
        "grip": det.get("grip", ""),
        "distance_cm": det.get("distance_cm", 0.0),
        "size_score": det.get("size_score", 0.0),
      }


class _DashboardHandler(BaseHTTPRequestHandler):
  def do_POST(self):
    state: DashboardState = self.server.state  # type: ignore[attr-defined]
    if self.path == "/api/set-stream":
      length = int(self.headers.get('Content-Length', '0'))
      body = self.rfile.read(length) if length > 0 else b''
      try:
        payload = json.loads(body.decode('utf-8')) if body else {}
        url = payload.get('stream_url') or payload.get('esp32_stream_url')
        base = payload.get('http_base')
        state.set_stream(url, base)
        self.send_response(200)
        self.end_headers()
        return
      except Exception:
        self.send_response(400)
        self.end_headers()
        return
    self.send_response(404)
    self.end_headers()

  def do_GET(self):
    state: DashboardState = self.server.state  # type: ignore[attr-defined]
    if self.path == "/":
      body = HTML_PAGE.encode("utf-8")
      self.send_response(200)
      self.send_header("Content-Type", "text/html; charset=utf-8")
      self.send_header("Content-Length", str(len(body)))
      self.send_header("Cache-Control", "no-cache, no-store, must-revalidate, max-age=0")
      self.send_header("Pragma", "no-cache")
      self.send_header("Expires", "0")
      self.end_headers()
      self.wfile.write(body)
      return

    if self.path == "/api/status":
      payload = json.dumps(state.snapshot()).encode("utf-8")
      self.send_response(200)
      self.send_header("Content-Type", "application/json")
      self.send_header("Content-Length", str(len(payload)))
      self.send_header("Access-Control-Allow-Origin", "*")
      self.end_headers()
      self.wfile.write(payload)
      return

    if self.path == "/api/stream-url":
      self.send_response(302)
      self.send_header("Location", state.esp32_stream_url)
      self.end_headers()
      return

    self.send_response(404)
    self.end_headers()

  def log_message(self, format, *args):
    return


class DashboardServer:
  def __init__(self, state: DashboardState, host: str = "127.0.0.1", port: int = 8765):
    self.state = state
    self.host = host
    self.port = port
    self._server = ThreadingHTTPServer((host, port), _DashboardHandler)
    self._server.state = state  # type: ignore[attr-defined]
    self._thread: Optional[threading.Thread] = None

  def start(self) -> None:
    self._thread = threading.Thread(target=self._server.serve_forever, daemon=True)
    self._thread.start()

  def stop(self) -> None:
    self._server.shutdown()
    self._server.server_close()
    if self._thread is not None:
      self._thread.join(timeout=1.0)
