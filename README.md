# Black Pearl — ESP32 AI Vision Robotic System

An integrated ESP32-CAM + Python AI platform for real-time object detection, robotic servo control, and autonomous decision-making. The system combines embedded firmware running on an ESP32-CAM with a PC-based Python AI pipeline for advanced computer vision tasks.

## Overview

Black Pearl is designed as a modular robotic vision system that can detect objects using YOLOv8, trigger servo control responses, and operate both locally and over a network. The architecture separates the capture/hardware layer (ESP32) from the AI processing layer (Python), connected via HTTP.

**Key capabilities:**
- Real-time JPEG/MJPEG video stream acquisition from ESP32-CAM
- YOLOv8 nano object detection pipeline
- Configurable servo control via PCA9685 (6 servos)
- Web-based dashboard for live monitoring and manual control
- Fallback stream handling (automatic MJPEG → JPEG switching)
- Headless operation support (no display required)

---

## Hardware Architecture

### ESP32-CAM Module
- **Microcontroller**: ESP32 with OV3660/OV2640 camera
- **Connectivity**: WiFi (STA + SoftAP modes)
- **Streaming**: Dual endpoints:
  - `/stream` — MJPEG stream (high bandwidth, can be flaky)
  - `/capture` — Single JPEG snapshot (reliable fallback)
- **Commands**: HTTP GET `/cmd?c=COMMAND` for servo control

### Servo Controller
- **PCA9685** 16-channel PWM board (I2C)
- **Channels 0-5**: 6 servos (open gripper, grip sizes, pan, tilt, etc.)
- **Power**: 5V 10A supply (separate from ESP32)

### PC Host
- **OS**: Windows 10+
- **Python**: 3.13+
- **CUDA/GPU**: Optional (YOLOv8 auto-detects; CPU fallback works)

---

## Software Stack

### Firmware (Arduino/ESP32)
**File**: `CameraWebServer_copy_20260502204740.ino`

Provides:
- Camera initialization (UXGA resolution, JPEG quality tuned)
- WiFi modes: STA (main router) with SoftAP fallback
- HTTP server with `/stream` and `/capture` endpoints
- Command parsing for servo control
- OTA updates via ArduinoOTA

**Compilation**: Use Arduino IDE or PlatformIO with ESP32 boards package + camera driver.

### PC AI Pipeline (Python 3.13)

#### Core Modules

**`camera_stream.py`** (240 lines)
- `CameraStreamReader` class: Manages frame acquisition
- Handles MJPEG parsing with fallback to `/capture` JPEG endpoint
- Thread-safe frame caching via `threading.Lock`
- **Fallback logic**: Tracks HTTP failures, auto-promotes `/capture` to primary mode after 2 MJPEG failures
- Exports: `CameraStreamReader` class, config constants

**`detection.py`** (120 lines)
- `YoloDetector` class: Wraps Ultralytics YOLOv8n
- `detect_largest(frame)` method: Returns largest detected object or None
- Confidence threshold: 0.35 (tunable)
- Distance estimation from bounding box (placeholder calibration)
- Exports: `YoloDetector` class

**`main.py`** (310 lines)
- Main orchestration loop
- Camera reader warmup (10s wait for first frame)
- Direct inline YOLO inference (no worker threads)
- Dashboard state updates (pre-YOLO for fast status)
- Servo command dispatch via HTTP
- Headless mode: `ENABLE_DISPLAY=0` disables OpenCV display
- Exports: `main()` function, `discover_esp32_host()` helper

**`dashboard.py`** (290 lines)
- Web UI server (port 8765 by default)
- `DashboardState` dataclass: Thread-safe state holder
- `/api/status` endpoint: Returns JSON with camera/detection/servo state
- HTML frontend: Auto-refresh 1s, servo buttons, live detection display
- POST endpoints: `/api/set-stream`, `/api/cmd` for control

**`voice.py`** (Optional, disabled by default)
- Voice command listener (currently stub)
- Can be enabled via `ENABLE_VOICE=1`

#### Dependencies
```
opencv-python==4.8.1
numpy==1.24.0
ultralytics==8.0.200
requests==2.31.0
```

---

## Installation & Setup

### 1. Flash ESP32 Firmware

```bash
# Install Arduino IDE or use PlatformIO
# Clone or open: CameraWebServer_copy_20260502204740.ino

# In board_config.h, select your camera model (e.g., CAMERA_MODEL_AI_THINKER)
# Set WiFi SSID and password in the .ino file
# Select Tools > Board > ESP32 > AI Thinker ESP32-CAM (or your model)
# Upload to ESP32-CAM
```

After upload, note the ESP32 IP address (printed to serial console).

### 2. Set Up Python Environment

```powershell
# On Windows, from project root:
cd pc_ai

# Create venv
python -m venv venv
.\venv\Scripts\Activate.ps1

# Install dependencies
pip install -r requirements.txt

# Download YOLO model (on first run, or manually)
python download_model.py
```

Alternatively, use existing venv at: `C:\Users\Shit OS\Documents\PythonEnvs\micarosoft_ai_venv`

### 3. Run the AI Stack

```powershell
$env:COMMAND_MODE="http"
$env:ENABLE_VOICE="0"
$env:ENABLE_DISPLAY="0"  # Use this for headless mode

python main.py
```

**Output** (expected):
```
CameraStream: attempting open -> http://192.168.4.1/stream
CameraStream: opened -> http://192.168.4.1/capture (mode=http-capture)
[Dashboard] Listening on port 8765
...
```

### 4. Access Dashboard

Open browser to: `http://localhost:8765`

Buttons available:
- OPEN, GRAB_S, GRAB_M, GRAB_L (gripper commands)
- LEFT, RIGHT, FWD, REV (pan/tilt or movement)
- STOP

Status pane shows:
- Camera connected: `true/false`
- Active stream URL
- Last detection: object class, confidence, bounding box
- AI state: READY, RUNNING, IDLE

---

## Configuration

### Environment Variables

| Variable | Default | Notes |
|----------|---------|-------|
| `ESP32_STREAM_URL` | `http://192.168.4.1/stream` | Primary stream endpoint |
| `ESP32_HTTP_BASE` | `http://192.168.4.1` | Base for `/cmd` requests |
| `COMMAND_MODE` | `http` | `http` or `serial` (serial not yet implemented) |
| `ENABLE_VOICE` | `0` | `1` to enable voice commands |
| `ENABLE_DISPLAY` | `1` | `0` to disable OpenCV window (headless) |
| `YOLO_CONFIDENCE` | `0.35` | Detection confidence threshold |
| `CAMERA_WARMUP_TIME` | `10` | Seconds to wait for first frame |

### Servo Mapping

Current mapping in `main.py` (editable):
```python
SERVO_COMMANDS = {
    "OPEN": "c=open",       # Gripper open
    "GRAB_S": "c=grab_s",   # Grab small
    "GRAB_M": "c=grab_m",   # Grab medium
    "GRAB_L": "c=grab_l",   # Grab large
    "LEFT": "c=left",       # Pan left
    "RIGHT": "c=right",     # Pan right
    "FWD": "c=fwd",         # Move forward (or tilt up)
    "REV": "c=rev",         # Move reverse (or tilt down)
    "STOP": "c=stop",       # Stop all servos
}
```

The ESP32 firmware parses these commands and drives PCA9685 PWM channels accordingly.

---

## Architecture Diagram

```
┌─────────────────────────────────────────────────────────────┐
│                      PC Host (Windows 10+)                   │
├─────────────────────────────────────────────────────────────┤
│                                                               │
│  ┌──────────────────────────────────────────────────────┐  │
│  │  Python AI Pipeline                                  │  │
│  │  ┌────────────────┐  ┌────────────┐  ┌────────────┐ │  │
│  │  │ CameraStream   │──│ YoloDetect ├──│ Dashboard  │ │  │
│  │  │   Reader       │  │            │  │   Server   │ │  │
│  │  └────────────────┘  └────────────┘  └────────────┘ │  │
│  │         ▲                    │              ▲        │  │
│  │         │ HTTP GET /capture  │              │        │  │
│  │         │ /stream            │              │ :8765  │  │
│  │         │                    ▼              │        │  │
│  │         └─────────────────────────────────────      │  │
│  │                                                      │  │
│  └──────────────────────────────────────────────────────┘  │
│                          ▲          ▼                       │
│                    HTTP  │          │ Servo commands        │
│                  GET/POST│          │ (HTTP GET /cmd)       │
│                          │          │                       │
└──────────────────────┬───┴──────────┴────────────────────────┘
                       │
         ┌─────────────┴─────────────┐
         │    WiFi (SoftAP)          │
         │    192.168.4.0/24         │
         │                           │
    ┌────▼────┐              ┌──────▼──────┐
    │          │              │             │
    │ ESP32    │◄─────I2C────►│ PCA9685     │
    │   -CAM   │              │ (6 Servos)  │
    │          │              │             │
    │ OV3660   │              └──────┬──────┘
    │ Camera   │                     │
    │          │                  5V 10A
    │ /stream  │                  (PWM)
    │ /capture │
    │          │
    └──────────┘
```

---

## Troubleshooting

### ESP32 Not Responding

1. **Check WiFi connection**: ESP32 should broadcast `micarosoft-cam` AP or connect to your main SSID
2. **Verify IP address**: Use `ping 192.168.4.1` or check serial console
3. **HTTP endpoint test**: 
   ```powershell
   Invoke-WebRequest -Uri "http://192.168.4.1/capture" -OutFile capture.jpg
   ```
   Should save a JPEG snapshot

### Camera Stuck on MJPEG

- The reader automatically falls back to `/capture` after 2 consecutive MJPEG failures
- Force fallback by restarting `main.py`
- Check ESP32 PSRAM usage (camera config in .ino)

### YOLOv8 Model Not Loading

- Ensure `yolov8n.pt` is in `pc_ai/` or run `python download_model.py`
- If CUDA errors, model will auto-fallback to CPU
- Check `requirements.txt` has `ultralytics>=8.0`

### Dashboard Not Responsive

- Verify `main.py` is running (should print "Listening on port 8765")
- Check Windows firewall allows Python on localhost:8765
- Restart Python process and refresh browser

### Servo Commands Not Working

1. **Test HTTP connectivity**: 
   ```powershell
   Invoke-WebRequest "http://192.168.4.1/cmd?c=open"
   ```
2. **Check PCA9685 I2C connection** (on ESP32):
   - SDA = GPIO 15, SCL = GPIO 13
   - Power: 5V, GND
3. **Verify servo wiring** on PCA9685 (signal, power, ground)
4. **Check ESP32 firmware** has PCA9685 driver compiled

---

## Project Roadmap

### Completed
- ✅ Dual-stream fallback (MJPEG + JPEG)
- ✅ YOLOv8 nano real-time inference
- ✅ Dashboard API + web UI
- ✅ Servo command pipeline (HTTP-based)
- ✅ Headless operation mode
- ✅ Frame reader stability improvements

### In Development
- 🔄 Auto-grip trigger based on detection confidence
- 🔄 Distance estimation calibration
- 🔄 Serial communication mode (UART) as fallback

### Planned
- 📋 Voice command integration (microphone input)
- 📋 Multi-object tracking (centroid tracking)
- 📋 OTA firmware updates
- 📋 Data logging + replay system
- 📋 Calibration UI for distance/angle mapping

---

## Contributing

This is a hackathon/hobby project. To extend:

1. **Add a new servo command**:  
   Edit `main.py` SERVO_COMMANDS dict and ESP32 firmware `/cmd` handler

2. **Tune YOLOv8 model**:  
   Swap `yolov8n.pt` for `yolov8s.pt` or `yolov8m.pt` (slower but more accurate)

3. **Implement voice**:  
   Uncomment `enable_voice()` in `main.py` and wire microphone input

4. **Add CI/CD**:  
   See `ci.yml` for GitHub Actions template (not yet active)

---

## License

No license specified. Use at your own risk.

---

## Contact & Support

Issues? Open an issue on GitHub or check the Serial console output for detailed error messages.

**Last Update**: May 3, 2026  
**System State**: Stable — all three core tasks verified (capture, detection, servo routing)  
**Next Phase**: Hardware servo testing and auto-grip logic
