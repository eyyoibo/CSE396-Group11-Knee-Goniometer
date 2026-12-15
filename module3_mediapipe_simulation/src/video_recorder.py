"""
Video Recorder — Raw Camera Frames to a Video File, Off the Capture Loop

Used by ``live_pipeline --record`` to keep the raw (un-annotated) camera
frames of a measurement run, so the same footage can be analysed again after
each fix (``live_pipeline --video``) and compared with the baseline.

Encoding a 1280x720 frame costs several milliseconds. Doing it inside the
capture loop would lower the very FPS the run is measuring, so frames are
handed to a background thread through a bounded queue. The queue blocks
instead of dropping when it is full: a recording with missing frames would be
useless for a before/after comparison, and a blocked put shows up in the
loop timing rather than going unnoticed.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import queue
import threading
from pathlib import Path
from typing import Any, Optional

# FourCC per container. mp4v plays in common players without extra codecs;
# MJPG in .avi is larger but cheaper to encode.
_FOURCC_BY_SUFFIX = {".mp4": "mp4v", ".avi": "MJPG", ".mkv": "MJPG"}
_STOP = object()


class VideoRecorder:
    """
    Writes BGR frames to a video file from a background thread.

    The file's frame rate is the nominal rate passed in (the camera driver's
    FPS). If the loop actually runs slower, the video plays back faster than
    real time; the CSV written alongside keeps the true per-frame timestamps.
    """

    def __init__(self, path: str, width: int, height: int, fps: float,
                 queue_size: int = 60) -> None:
        """
        Args:
            path: Output file; the suffix picks the codec (.mp4, .avi, .mkv).
            width, height: Frame size in pixels; every frame must match it.
            fps: Nominal frame rate stored in the file.
            queue_size: Frames buffered between the loop and the writer
                thread (60 = 2 s at 30 FPS) before ``write`` blocks.
        """
        self.path = Path(path)
        self.width = int(width)
        self.height = int(height)
        self.fps = float(fps) if fps and fps > 0 else 30.0
        self.frames_written = 0
        self._queue: "queue.Queue[Any]" = queue.Queue(maxsize=max(1, queue_size))
        self._thread: Optional[threading.Thread] = None
        self._writer: Any = None
        self._error: Optional[str] = None

    def start(self) -> None:
        """
        Opens the output file and starts the writer thread.

        Raises:
            ValueError: unsupported file suffix.
            OSError: OpenCV could not open the file for writing.
        """
        import cv2

        fourcc = _FOURCC_BY_SUFFIX.get(self.path.suffix.lower())
        if fourcc is None:
            raise ValueError(
                f"Unsupported video suffix '{self.path.suffix}'; use one of "
                f"{', '.join(sorted(_FOURCC_BY_SUFFIX))}."
            )
        self.path.parent.mkdir(parents=True, exist_ok=True)
        writer = cv2.VideoWriter(str(self.path), cv2.VideoWriter_fourcc(*fourcc),
                                 self.fps, (self.width, self.height))
        if not writer.isOpened():
            raise OSError(f"Could not open '{self.path}' for writing.")
        self._writer = writer
        self._thread = threading.Thread(target=self._run, name="VideoRecorder", daemon=True)
        self._thread.start()

    def write(self, frame: Any) -> None:
        """
        Queues a copy of one BGR frame. The caller may draw on its own frame
        afterwards. Blocks while the queue is full.
        """
        if self._thread is None:
            raise RuntimeError("VideoRecorder.start() was not called.")
        self._queue.put(frame.copy())

    def stop(self) -> None:
        """Writes the queued frames, then closes the file. Safe to call twice."""
        if self._thread is None:
            return
        self._queue.put(_STOP)
        self._thread.join()
        self._thread = None
        if self._writer is not None:
            self._writer.release()
            self._writer = None
        if self._error:
            raise OSError(self._error)

    def _run(self) -> None:
        while True:
            item = self._queue.get()
            if item is _STOP:
                return
            if self._error:
                continue  # keep draining so write() never blocks forever
            h, w = item.shape[:2]
            if (w, h) != (self.width, self.height):
                self._error = (f"Frame size {w}x{h} does not match the recording "
                               f"size {self.width}x{self.height}.")
                continue
            self._writer.write(item)
            self.frames_written += 1
