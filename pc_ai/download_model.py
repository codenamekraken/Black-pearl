#!/usr/bin/env python
import os
import sys

os.chdir(r'c:\Users\Shit OS\Documents\Arduino\micarosoft\CameraWebServer_copy_20260502204740\pc_ai')

print("[1] Importing YOLO...")
from ultralytics import YOLO

print("[2] Downloading/loading YOLOv8n model...")
try:
    model = YOLO("yolov8n.pt", verbose=False)
    print("[3] ✅ Model loaded successfully")
    size_mb = os.path.getsize('yolov8n.pt') / 1024 / 1024
    print(f"[4] Model file size: {size_mb:.2f} MB")
    sys.exit(0)
except Exception as e:
    print(f"[ERROR] {e}")
    import traceback
    traceback.print_exc()
    sys.exit(1)
