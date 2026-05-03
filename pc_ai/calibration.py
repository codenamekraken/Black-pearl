import json
import statistics
import time
from typing import Dict, List, Optional

import cv2

from detection import YoloDetector
from camera_stream import CameraStreamReader


class CalibrationSession:
    def __init__(self, camera: CameraStreamReader, detector: YoloDetector):
        self.camera = camera
        self.detector = detector
        self.samples: Dict[str, List[float]] = {"SMALL": [], "MEDIUM": [], "LARGE": []}

    def run(self) -> Optional[Dict[str, float]]:
        print("Calibration mode: press 1=SMALL, 2=MEDIUM, 3=LARGE, s=save, q=quit")
        self.camera.start()
        try:
            while True:
                frame = self.camera.get_frame()
                if frame is None:
                    time.sleep(0.02)
                    continue

                det = self.detector.detect_largest(frame)
                vis = frame.copy()
                label = "-"
                size_score = None
                if det is not None:
                    x1, y1, x2, y2 = det["bbox"]
                    cv2.rectangle(vis, (x1, y1), (x2, y2), (0, 255, 0), 2)
                    size_score = float(det.get("size_score", 0.0))
                    label = f"size={size_score:.3f}"
                    cv2.putText(vis, label, (x1, max(20, y1 - 10)), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 0), 2)

                cv2.imshow("Calibration", vis)
                k = cv2.waitKey(1) & 0xFF
                if k == ord("q"):
                    print("Calibration cancelled")
                    return None
                if k == ord("1") and size_score is not None:
                    self.samples["SMALL"].append(size_score)
                    print(f"Recorded SMALL sample: {size_score:.4f}")
                if k == ord("2") and size_score is not None:
                    self.samples["MEDIUM"].append(size_score)
                    print(f"Recorded MEDIUM sample: {size_score:.4f}")
                if k == ord("3") and size_score is not None:
                    self.samples["LARGE"].append(size_score)
                    print(f"Recorded LARGE sample: {size_score:.4f}")
                if k == ord("s"):
                    thresholds = self.compute_thresholds()
                    if thresholds:
                        self.save_thresholds(thresholds)
                        print(f"Saved thresholds: {thresholds}")
                        return thresholds
                    else:
                        print("Not enough samples to compute thresholds")

        finally:
            self.camera.stop()
            cv2.destroyWindow("Calibration")

    def compute_thresholds(self) -> Optional[Dict[str, float]]:
        # Need at least one sample per class to compute medians
        medians: Dict[str, float] = {}
        for k, v in self.samples.items():
            if not v:
                return None
            medians[k] = float(statistics.median(v))

        small_m = medians["SMALL"]
        med_m = medians["MEDIUM"]
        large_m = medians["LARGE"]

        # ensure ordering
        ordered = sorted([(small_m, "small"), (med_m, "med"), (large_m, "large")])
        small_m, med_m, large_m = ordered[0][0], ordered[1][0], ordered[2][0]

        t1 = float((small_m + med_m) / 2.0)
        t2 = float((med_m + large_m) / 2.0)
        return {"t1": t1, "t2": t2}

    def save_thresholds(self, thresholds: Dict[str, float], path: str = "calibration.json") -> None:
        data = {"thresholds": thresholds, "samples": self.samples}
        with open(path, "w", encoding="utf-8") as f:
            json.dump(data, f, indent=2)
