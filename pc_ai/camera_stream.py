import threading
import time
import os
from urllib.parse import urlparse
from typing import Optional

import cv2
import numpy as np
import requests


class CameraStreamReader:
    def __init__(self, stream_url: str):
        self.stream_url = stream_url
        self.active_stream_url: Optional[str] = None
        self._http_url: Optional[str] = None
        self._cap = None
        self._lock = threading.Lock()
        self._latest_frame = None
        self._running = False
        self._thread = None
        self._http_failures = 0
        self._capture_only = False

    def start(self) -> None:
        # Reduce network hangs for MJPEG over HTTP when FFmpeg backend is used.
        os.environ.setdefault("OPENCV_FFMPEG_CAPTURE_OPTIONS", "timeout;5000000|rw_timeout;5000000")
        self._running = True
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def _build_candidates(self):
        # Build a short list of likely URLs to try, ordered by preference.
        candidates = []
        if self.stream_url:
            candidates.append(self.stream_url)

        # If user supplied a URL, try variations (with/without explicit port/path)
        try:
            p = urlparse(self.stream_url or "")
            host = p.hostname
            port = p.port
            if host:
                # try root on port 80
                candidates.append(f"http://{host}/stream")
                candidates.append(f"http://{host}/")
                # common ESP32 alternate port
                candidates.append(f"http://{host}:81/stream")
                candidates.append(f"http://{host}:81/")
        except Exception:
            pass

        # Finally, try the SoftAP fallback commonly used by ESP32 modules
        candidates.append("http://192.168.4.1:81/stream")

        # Deduplicate while preserving order
        seen = set()
        out = []
        for c in candidates:
            if not c or c in seen:
                continue
            seen.add(c)
            out.append(c)
        return out

    def _read_one_mjpeg_frame(self, url: str, timeout_sec: float = 3.0):
        """Read one JPEG frame directly from an MJPEG HTTP stream."""
        try:
            deadline = time.time() + max(1.0, timeout_sec)
            with requests.get(url, stream=True, timeout=(2, timeout_sec)) as r:
                if r.status_code != 200:
                    return None
                data = b""
                for chunk in r.iter_content(chunk_size=2048):
                    if time.time() > deadline:
                        return None
                    if not chunk:
                        continue
                    data += chunk
                    a = data.find(b"\xff\xd8")
                    b = data.find(b"\xff\xd9")
                    if a != -1 and b != -1 and b > a:
                        jpg = data[a:b + 2]
                        arr = np.frombuffer(jpg, dtype=np.uint8)
                        frame = cv2.imdecode(arr, cv2.IMREAD_COLOR)
                        return frame
                    if len(data) > 2_000_000:
                        data = data[-200_000:]
        except Exception:
            return None
        return None

    def _read_one_jpeg(self, url: str, timeout_sec: float = 3.0):
        """Read one JPEG image from a snapshot endpoint like /capture."""
        try:
            r = requests.get(url, timeout=(2, timeout_sec))
            if r.status_code != 200:
                return None
            if not r.content:
                return None
            arr = np.frombuffer(r.content, dtype=np.uint8)
            frame = cv2.imdecode(arr, cv2.IMREAD_COLOR)
            return frame
        except Exception:
            return None

    def _promote_capture_mode(self, capture_url: str, frame):
        self._http_url = capture_url
        self._capture_only = True
        self._http_failures = 0
        self.active_stream_url = capture_url
        with self._lock:
            self._latest_frame = frame
        print(f"CameraStream: opened -> {capture_url} (mode=http-capture)")

    @staticmethod
    def _capture_url_for(stream_url: str) -> str:
        if not stream_url:
            return ""
        if "/stream" in stream_url:
            return stream_url.replace("/stream", "/capture")
        if stream_url.endswith("/"):
            return stream_url + "capture"
        return stream_url + "/capture"

    def _run(self) -> None:
        while self._running:
            # If HTTP-MJPEG mode is active, keep pulling frames directly.
            if self._http_url:
                if self._capture_only or "/capture" in self._http_url:
                    frame = self._read_one_jpeg(self._http_url, timeout_sec=2.0)
                else:
                    frame = self._read_one_mjpeg_frame(self._http_url, timeout_sec=3.0)
                    if frame is None:
                        # Some ESP32 builds are more stable on single JPEG capture endpoint.
                        capture_url = self._capture_url_for(self._http_url)
                        if capture_url:
                            frame = self._read_one_jpeg(capture_url, timeout_sec=2.0)
                            if frame is not None:
                                self._promote_capture_mode(capture_url, frame)
                                continue
                if frame is not None:
                    self._http_failures = 0
                    with self._lock:
                        self._latest_frame = frame
                    continue
                self._http_failures += 1
                if self._http_failures < 3:
                    time.sleep(0.05)
                    continue
                # Drop back to discovery/open logic if HTTP read fails.
                self._http_url = None
                self._capture_only = False
                self._http_failures = 0

            if self._cap is None or not self._cap.isOpened():
                tried = []
                candidates = self._build_candidates()
                opened = False
                for url in candidates:
                    tried.append(url)
                    print(f"CameraStream: attempting open -> {url}")

                    # Try snapshot endpoint first for stability.
                    capture_url = self._capture_url_for(url)
                    frame = self._read_one_jpeg(capture_url, timeout_sec=2.0) if capture_url else None
                    if frame is not None:
                        self._promote_capture_mode(capture_url, frame)
                        opened = True
                        break

                    # First try direct HTTP-MJPEG decoding (most reliable for ESP32 streams).
                    frame = self._read_one_mjpeg_frame(url, timeout_sec=2.5)
                    if frame is not None:
                        self._http_url = url
                        self._capture_only = False
                        self._http_failures = 0
                        self.active_stream_url = url
                        with self._lock:
                            self._latest_frame = frame
                        opened = True
                        print(f"CameraStream: opened -> {url} (mode=http-mjpeg)")
                        break
                if not opened:
                    print(f"CameraStream: failed to open any stream (tried: {tried})")
                    time.sleep(1.0)
                    continue

                # If HTTP-MJPEG mode opened successfully, loop back and keep reading via _http_url.
                if self._http_url:
                    continue

            if self._cap is None:
                time.sleep(0.05)
                continue

            ok, frame = self._cap.read()
            if not ok:
                time.sleep(0.05)
                continue

            with self._lock:
                self._latest_frame = frame

        if self._cap is not None:
            self._cap.release()

    def get_frame(self):
        with self._lock:
            if self._latest_frame is None:
                return None
            return self._latest_frame.copy()

    def set_stream_url(self, new_url: str) -> None:
        """Change the target stream URL at runtime. This forces the reader to reconnect."""
        with self._lock:
            if new_url == self.stream_url:
                return
            self.stream_url = new_url
            self.active_stream_url = None
            # close existing capture so _run will reopen with new URL
            try:
                if self._cap is not None:
                    try:
                        self._cap.release()
                    except Exception:
                        pass
                    self._cap = None
            except Exception:
                pass

    def stop(self) -> None:
        self._running = False
        if self._thread is not None:
            self._thread.join(timeout=1.0)
