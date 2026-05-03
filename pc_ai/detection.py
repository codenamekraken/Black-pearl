from typing import Any, Dict, Optional

from ultralytics import YOLO


class YoloDetector:
    def __init__(self, model_path: str = "yolov8n.pt", conf: float = 0.35, thresholds: Optional[Dict[str, float]] = None):
        self.model = YOLO(model_path)
        self.conf = conf
        # thresholds: expects dict with keys 't1' and 't2' where:
        # SMALL if size_score < t1, MEDIUM if size_score < t2, else LARGE
        if thresholds is None:
            thresholds = {"t1": 0.18, "t2": 0.32}
        self.t1 = float(thresholds.get("t1", 0.18))
        self.t2 = float(thresholds.get("t2", 0.32))

    def estimate_grip(self, size_score: float) -> str:
        if size_score < self.t1:
            return "SMALL"
        if size_score < self.t2:
            return "MEDIUM"
        return "LARGE"

    @staticmethod
    def estimate_distance_cm(size_score: float) -> float:
        if size_score <= 0:
            return 0.0
        estimated = 25.0 / max(size_score, 0.05)
        return float(max(10.0, min(200.0, estimated)))

    def detect_largest(self, frame: Any) -> Optional[Dict[str, Any]]:
        results = self.model.predict(source=frame, conf=self.conf, verbose=False)
        if not results:
            return None

        r = results[0]
        if r.boxes is None or len(r.boxes) == 0:
            return None

        h, w = frame.shape[:2]
        frame_area = float(w * h)

        best = None
        best_area = 0.0

        for box in r.boxes:
            x1, y1, x2, y2 = box.xyxy[0].tolist()
            bw = max(0.0, x2 - x1)
            bh = max(0.0, y2 - y1)
            area = bw * bh
            if area > best_area:
                cls_id = int(box.cls[0]) if box.cls is not None else -1
                name = r.names.get(cls_id, str(cls_id)) if hasattr(r, "names") else str(cls_id)
                conf = float(box.conf[0]) if box.conf is not None else 0.0
                width_ratio = bw / float(w) if w > 0 else 0.0
                height_ratio = bh / float(h) if h > 0 else 0.0
                size_score = max(width_ratio, height_ratio)
                best = {
                    "bbox": (int(x1), int(y1), int(x2), int(y2)),
                    "width": int(bw),
                    "height": int(bh),
                    "area": float(area),
                    "area_ratio": area / frame_area if frame_area > 0 else 0.0,
                    "width_ratio": width_ratio,
                    "height_ratio": height_ratio,
                    "size_score": size_score,
                    "class_name": name,
                    "confidence": conf,
                }
                best_area = area

        if best is None:
            return None

        best["grip"] = self.estimate_grip(best["size_score"])
        best["distance_cm"] = self.estimate_distance_cm(best["size_score"])
        return best
