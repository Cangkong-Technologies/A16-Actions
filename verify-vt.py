"""Decode the 60-frame NV12 bar tests with OpenCV. Usage: python verify-vt.py test.h264 test.hevc"""
import sys
import cv2
import numpy as np


def verify(path):
    cap = cv2.VideoCapture(path)
    try:
        for frame in range(60):
            ok, image = cap.read()
            if not ok or image.shape != (1440, 2560, 3):
                raise ValueError(f"{path} missing or wrong dimensions at frame {frame}")
            bright = image[::120, :, 1].mean(0) > 128
            expected = np.zeros(2560, dtype=bool)
            expected[40 * frame:40 * frame + 160] = True
            if not np.array_equal(bright, expected):
                raise ValueError(f"{path} wrong bar at frame {frame}")
        if cap.read()[0]:
            raise ValueError(f"{path} extra frame after 60")
        print(f"{path} PASS 60/60 QHD moving bar")
    finally:
        cap.release()


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("Provide one or more raw H.264 or HEVC test files")
    for name in sys.argv[1:]:
        verify(name)
