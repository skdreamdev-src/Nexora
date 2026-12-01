"""Nexora webcam motion-tracking service.

Pipeline: camera -> MediaPipe pose landmarks -> calibration/normalisation ->
smoothing -> action classifier -> Tracking Event Protocol v1 over UDP.

Only ``capture`` touches OpenCV/MediaPipe (lazily); everything else is pure
Python + numpy and is tested with synthetic landmark data.
"""

__version__ = "0.1.0"
