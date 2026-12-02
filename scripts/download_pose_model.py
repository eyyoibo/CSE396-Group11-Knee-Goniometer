"""
Downloads the MediaPipe Pose Landmarker model used by Module 3.

Usage:
    python scripts/download_pose_model.py            # full model (default)
    python scripts/download_pose_model.py --variant lite
    python scripts/download_pose_model.py --variant heavy

The file is saved to module3_mediapipe_simulation/models/ (git-ignored).

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""

import argparse
import sys
import urllib.request
from pathlib import Path

BASE_URL = (
    "https://storage.googleapis.com/mediapipe-models/pose_landmarker/"
    "pose_landmarker_{variant}/float16/latest/pose_landmarker_{variant}.task"
)
MODELS_DIR = Path(__file__).resolve().parent.parent / "module3_mediapipe_simulation" / "models"


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--variant", choices=("lite", "full", "heavy"), default="full")
    parser.add_argument("--force", action="store_true", help="re-download even if the file exists")
    args = parser.parse_args()

    MODELS_DIR.mkdir(parents=True, exist_ok=True)
    target = MODELS_DIR / f"pose_landmarker_{args.variant}.task"
    if target.is_file() and not args.force:
        print(f"Model already present: {target}")
        return 0

    url = BASE_URL.format(variant=args.variant)
    print(f"Downloading {url}")
    tmp = target.with_suffix(".part")
    try:
        urllib.request.urlretrieve(url, tmp)
    except OSError as exc:
        print(f"Download failed: {exc}", file=sys.stderr)
        tmp.unlink(missing_ok=True)
        return 1
    tmp.replace(target)
    print(f"Saved {target} ({target.stat().st_size / 1e6:.1f} MB)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
