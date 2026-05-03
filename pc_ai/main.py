import argparse
import json
import queue
import threading
import time
import os
import socket
from concurrent.futures import ThreadPoolExecutor, as_completed
from typing import Any, Dict, List, Optional, Tuple, cast

import cv2
import numpy as np
import requests

from camera_stream import CameraStreamReader
from controller import DecisionController, Esp32CommandSender, Esp32Target
from detection import YoloDetector
from dashboard import DashboardServer, DashboardState
from voice import VoiceListener
from calibration import CalibrationSession


DEFAULT_HTTP_HOST = ""


def discover_esp32_host() -> str:
    auto_discover = os.getenv("ESP32_AUTO_DISCOVER", "0").strip().lower() in ("1", "true", "yes")
    configured_http = os.getenv("ESP32_HTTP_BASE", "").strip()
    configured_stream = os.getenv("ESP32_STREAM_URL", "").strip()
    if configured_http:
        return configured_http
    if configured_stream:
        if "://" in configured_stream:
            return configured_stream.split("://", 1)[1].split("/", 1)[0].split(":", 1)[0]
        return configured_stream.split("/", 1)[0].split(":", 1)[0]

    # Fast default startup: skip network-wide probing unless explicitly enabled.
    if not auto_discover:
        return "192.168.4.1"

    candidates: List[str] = []
    try:
        probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        probe.connect(("8.8.8.8", 80))
        local_ip = probe.getsockname()[0]
        probe.close()
        octets = local_ip.split(".")
        if len(octets) == 4:
            prefix = ".".join(octets[:3])
            candidates.extend([f"{prefix}.{i}" for i in range(1, 255)])
    except Exception:
        pass

    for fallback_prefix in ("192.168.1", "192.168.0", "192.168.4"):
        candidates.extend([f"{fallback_prefix}.{i}" for i in range(2, 60)])

    seen: set[str] = set()
    hosts: List[str] = []
    for host in candidates:
        if host not in seen:
            seen.add(host)
            hosts.append(host)

    def probe_host(host: str) -> Optional[str]:
        try:
            url = f"http://{host}:81/stream"
            r = requests.get(url, stream=True, timeout=0.25)
            content_type = r.headers.get("Content-Type", "")
            if r.status_code == 200 and "multipart/x-mixed-replace" in content_type:
                r.close()
                return host
            r.close()
        except Exception:
            return None
        return None

    with ThreadPoolExecutor(max_workers=32) as executor:
        futures = [executor.submit(probe_host, host) for host in hosts]
        for future in as_completed(futures):
            found = future.result()
            if found:
                return found

    return "192.168.4.1"


ESP32_HOST = discover_esp32_host()
ESP32_STREAM_URL = os.getenv("ESP32_STREAM_URL", f"http://{ESP32_HOST}/stream")
ESP32_HTTP_BASE = os.getenv("ESP32_HTTP_BASE", f"http://{ESP32_HOST}")

# Choose one mode: "http" or "serial"
COMMAND_MODE = os.getenv("COMMAND_MODE", "http").lower()
SERIAL_PORT = os.getenv("SERIAL_PORT", "COM6")
SERIAL_BAUD = int(os.getenv("SERIAL_BAUD", "115200"))
ENABLE_VOICE = os.getenv("ENABLE_VOICE", "1").strip().lower() not in ("0", "false", "no")
ENABLE_DISPLAY = os.getenv("ENABLE_DISPLAY", "0").strip().lower() in ("1", "true", "yes")


class DetectionWorker:
    def __init__(self, camera: CameraStreamReader, detector: YoloDetector):
        self.camera = camera
        self.detector = detector
        self._running = False
        self._thread = None
        self._lock = threading.Lock()
        self._latest_det: Optional[Dict[str, Any]] = None
        self._latest_frame: Optional[np.ndarray] = None

    def start(self):
        self._running = True
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def _run(self):
        while self._running:
            frame = self.camera.get_frame()
            if frame is None:
                time.sleep(0.02)
                continue

            frame = cast(np.ndarray, frame)

            # Publish frame immediately so UI connection state is responsive,
            # even if detection takes longer.
            with self._lock:
                self._latest_frame = frame

            try:
                det = self.detector.detect_largest(frame)
            except Exception:
                det = None

            with self._lock:
                self._latest_det = det

    def get_latest(self) -> Tuple[Optional[np.ndarray], Optional[Dict[str, Any]]]:
        with self._lock:
            return self._latest_frame.copy() if self._latest_frame is not None else None, self._latest_det

    def stop(self):
        self._running = False
        if self._thread is not None:
            self._thread.join(timeout=1.0)


def draw_overlay(frame: Any, det: Optional[Dict[str, Any]], status_text: str = "") -> Any:
    if frame is None:
        return None

    out = frame.copy()
    if det:
        x1, y1, x2, y2 = det["bbox"]
        cv2.rectangle(out, (x1, y1), (x2, y2), (0, 255, 0), 2)
        distance = det.get("distance_cm")
        distance_text = f" dist={distance:.1f}cm" if isinstance(distance, (int, float)) and distance > 0 else ""
        label = f"{det['class_name']} {det['confidence']:.2f} grip={det['grip']}{distance_text}"
        cv2.putText(out, label, (x1, max(20, y1 - 10)), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (0, 255, 0), 2)

    if status_text:
        cv2.putText(out, status_text, (10, 25), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 200, 255), 2)

    return out


def main():
    global ESP32_STREAM_URL, ESP32_HTTP_BASE
    parser = argparse.ArgumentParser()
    parser.add_argument("--calibrate", action="store_true", help="Run interactive calibration and save thresholds")
    parser.add_argument("--calibration-file", default="calibration.json", help="Calibration JSON file path")
    args = parser.parse_args()

    # Load thresholds if present
    thresholds = None
    try:
        if os.path.exists(args.calibration_file):
            with open(args.calibration_file, "r", encoding="utf-8") as f:
                data = json.load(f)
                thresholds = data.get("thresholds") or data.get("t")
    except Exception:
        thresholds = None

    camera = CameraStreamReader(ESP32_STREAM_URL)
    detector = YoloDetector(model_path="yolov8n.pt", conf=0.35, thresholds=thresholds)

    if args.calibrate:
        session = CalibrationSession(camera, detector)
        new_thresholds = session.run()
        if new_thresholds:
            # save to requested file
            try:
                with open(args.calibration_file, "w", encoding="utf-8") as f:
                    json.dump({"thresholds": new_thresholds, "generated_by": "calibration"}, f, indent=2)
                print(f"Calibration saved to {args.calibration_file}")
            except Exception as e:
                print(f"Failed to save calibration: {e}")
        return

    voice = VoiceListener() if ENABLE_VOICE else None

    target = Esp32Target(
        mode=COMMAND_MODE,
        http_base=ESP32_HTTP_BASE,
        serial_port=SERIAL_PORT,
        baudrate=SERIAL_BAUD,
    )
    sender = Esp32CommandSender(target)
    controller = DecisionController(sender=sender, consecutive_required=3)
    dashboard_state = DashboardState(
        esp32_stream_url=ESP32_STREAM_URL,
        esp32_http_base=ESP32_HTTP_BASE,
        voice_enabled=ENABLE_VOICE,
    )
    dashboard = DashboardServer(dashboard_state, port=int(os.getenv("DASHBOARD_PORT", "8765")))

    camera.start()
    warmup_deadline = time.time() + 10.0
    while camera.get_frame() is None and time.time() < warmup_deadline:
        time.sleep(0.1)
    try:
        dashboard_state.active_stream_url = getattr(camera, "active_stream_url", None) or ESP32_STREAM_URL
        dashboard_state.update_detection(
            None,
            camera_connected=bool(getattr(camera, "active_stream_url", None) or camera.get_frame() is not None),
            ai_state="READY",
            last_command=dashboard_state.last_command,
        )
    except Exception:
        pass
    if voice is not None:
        voice.start()
    dashboard.start()

    status = "READY"
    last_heartbeat = 0.0

    try:
        while True:
            latest_action = None
            try:
                while True:
                    if voice is not None:
                        event = str(voice.events.get_nowait())
                        result = controller.handle_voice_event(event)
                        if result:
                            status = f"VOICE: {result}"
                            latest_action = result
            except queue.Empty:
                pass

            direct_frame = cast(Optional[np.ndarray], camera.get_frame())
            frame = direct_frame
            has_frame = frame is not None
            dashboard_state.update_detection(
                None,
                camera_connected=has_frame,
                ai_state=status,
                last_command=latest_action or dashboard_state.last_command,
            )

            det = None
            if frame is not None:
                try:
                    det = detector.detect_largest(frame)
                except Exception:
                    det = None

            action = controller.update_with_detection(det)
            if action:
                status = f"ACTION: {action}"
                latest_action = action

            # Use direct_frame for immediate connection check (independent of detection worker latency)
            has_frame = direct_frame is not None or bool(getattr(camera, "active_stream_url", None))
            now = time.time()
            if ENABLE_DISPLAY or now - last_heartbeat >= 2.0:
                print(f"[MAIN] frame={frame is not None}, direct_frame={direct_frame is not None}, det={det is not None}, camera_connected={has_frame}")
                last_heartbeat = now

            dashboard_state.update_detection(
                det,
                camera_connected=has_frame,
                ai_state=status,
                last_command=latest_action or dashboard_state.last_command,
            )

            # expose which stream URL is actually active (camera may have fallen back)
            try:
                dashboard_state.active_stream_url = getattr(camera, "active_stream_url", None) or ESP32_STREAM_URL
            except Exception:
                pass

            # If dashboard requested a different stream URL, apply it to the camera reader
            try:
                snap = dashboard_state.snapshot()
                req_url = snap.get("esp32_stream_url")
                req_base = snap.get("esp32_http_base")
                if req_url and getattr(camera, "stream_url", None) != req_url:
                    print(f"Applying requested stream URL from dashboard: {req_url}")
                    try:
                        camera.set_stream_url(req_url)
                        ESP32_STREAM_URL = req_url
                        if req_base:
                            ESP32_HTTP_BASE = req_base
                    except Exception as e:
                        print(f"Failed to set camera stream URL: {e}")
            except Exception:
                pass

            if ENABLE_DISPLAY:
                vis = draw_overlay(frame, det, status)
                if vis is not None:
                    cv2.imshow("Reflex Smart Wearable", vis)

                if cv2.waitKey(1) & 0xFF == ord("q"):
                    break

            if not ENABLE_DISPLAY:
                time.sleep(0.01)

    finally:
        if voice is not None:
            voice.stop()
        camera.stop()
        sender.close()
        dashboard.stop()
        cv2.destroyAllWindows()


if __name__ == "__main__":
    main()
