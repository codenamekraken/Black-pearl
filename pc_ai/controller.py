import time
from collections import deque
from dataclasses import dataclass
from typing import Any, Dict, Optional

import requests
import serial


@dataclass
class Esp32Target:
    mode: str  # "http" or "serial"
    http_base: str = "http://192.168.1.100"
    serial_port: str = "COM6"
    baudrate: int = 115200


class Esp32CommandSender:
    def __init__(self, target: Esp32Target):
        self.target = target
        self._ser = None
        if self.target.mode == "serial":
            self._ser = serial.Serial(self.target.serial_port, self.target.baudrate, timeout=0.2)

    def send(self, cmd: str) -> bool:
        try:
            if self.target.mode == "http":
                r = requests.get(f"{self.target.http_base}/cmd", params={"c": cmd}, timeout=1.5)
                return r.status_code == 200
            if self.target.mode == "serial" and self._ser is not None:
                self._ser.write((cmd + "\n").encode("utf-8"))
                return True
        except Exception:
            return False
        return False

    def close(self) -> None:
        if self._ser is not None:
            self._ser.close()


class DecisionController:
    def __init__(self, sender: Esp32CommandSender, consecutive_required: int = 3):
        self.sender = sender
        self.consecutive_required = consecutive_required
        self._grip_history = deque(maxlen=consecutive_required)
        self._grab_trigger_at = 0.0
        self._grab_window_sec = 3.0

    def handle_voice_event(self, event: str) -> Optional[str]:
        if event == "GRAB_TRIGGER":
            self._grab_trigger_at = time.time()
            self._grip_history.clear()
            return "ARMED_GRAB"

        if event in ("OPEN", "LEFT", "RIGHT"):
            self.sender.send(event)
            return event

        return None

    def update_with_detection(self, det: Optional[Dict[str, Any]]) -> Optional[str]:
        # If no voice trigger -> do nothing
        if time.time() - self._grab_trigger_at > self._grab_window_sec:
            return None

        if not det:
            return None

        grip = det.get("grip")
        if grip not in ("SMALL", "MEDIUM", "LARGE"):
            return None

        self._grip_history.append(grip)
        if len(self._grip_history) < self.consecutive_required:
            return None

        if len(set(self._grip_history)) == 1:
            cmd = f"GRAB_{grip}"
            ok = self.sender.send(cmd)
            self._grab_trigger_at = 0.0
            self._grip_history.clear()
            return cmd if ok else "SEND_FAILED"

        return None
