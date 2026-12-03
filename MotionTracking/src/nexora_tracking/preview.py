"""A mirrored camera window for set-up and troubleshooting: ``run --preview``."""

from __future__ import annotations

from typing import Any

from .capture import CapturedFrame
from .live import LiveTracker

_EDGES = ((1, 2), (1, 3), (3, 5), (2, 4), (4, 6), (1, 7), (2, 8), (7, 8))


class LivePreview:
    TITLE = "Nexora camera (q or Esc closes this window)"

    def __init__(self) -> None:
        import cv2

        self._cv2 = cv2
        self.quit = False
        cv2.namedWindow(self.TITLE, cv2.WINDOW_NORMAL)

    def show(self, frame: CapturedFrame, tracker: LiveTracker, fps: float) -> None:
        cv2 = self._cv2
        img: Any = cv2.flip(frame.image, 1)
        h, w = img.shape[:2]
        fig = [(int(x * w), int(y * h), v) for x, y, v in tracker.pose.figure]
        for a, b in _EDGES:
            if fig and min(fig[a][2], fig[b][2]) > 0.35:
                cv2.line(img, fig[a][:2], fig[b][:2], (0, 200, 255), 3)
        text = f"{tracker.pose.state.value} {tracker.pose.hint}  {fps:.0f} fps"
        cv2.putText(img, text, (10, 26), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 0, 0), 4, cv2.LINE_AA)
        cv2.putText(img, text, (10, 26), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (80, 255, 80), 1, cv2.LINE_AA)
        cv2.imshow(self.TITLE, img)
        if (cv2.waitKey(1) & 0xFF) in (27, ord("q")):
            self.quit = True
