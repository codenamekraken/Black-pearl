import queue
import threading
from typing import Optional

import speech_recognition as sr


class VoiceListener:
    def __init__(self):
        self._recognizer = sr.Recognizer()
        self._queue: queue.Queue[str] = queue.Queue()
        self._running = False
        self._thread = None

    @property
    def events(self):
        return self._queue

    @staticmethod
    def _map_text_to_event(text: str) -> Optional[str]:
        t = text.lower().strip()
        if "grab" in t:
            return "GRAB_TRIGGER"
        if "open" in t:
            return "OPEN"
        if "left" in t:
            return "LEFT"
        if "right" in t:
            return "RIGHT"
        return None

    def start(self) -> None:
        self._running = True
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def _run(self) -> None:
        try:
            with sr.Microphone() as mic:
                self._recognizer.adjust_for_ambient_noise(mic, duration=1)
                while self._running:
                    try:
                        audio = self._recognizer.listen(mic, timeout=1, phrase_time_limit=2)
                        text = self._recognizer.recognize_google(audio)
                        event = self._map_text_to_event(text)
                        if event:
                            self._queue.put(event)
                    except sr.WaitTimeoutError:
                        continue
                    except (sr.UnknownValueError, sr.RequestError, ConnectionError, OSError):
                        continue
                    except Exception:
                        continue
        except Exception:
            return

    def stop(self) -> None:
        self._running = False
        if self._thread is not None:
            self._thread.join(timeout=1.0)
