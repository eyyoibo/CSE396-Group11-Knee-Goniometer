# Copilot Instructions — Knee Goniometer & Pose Estimation

## Project Context
This is an engineering kinematics project that builds a wearable wireless knee goniometer using two incremental rotary encoders interfaced with an ESP32 microcontroller, and cross-validates its measurements against single-camera markerless pose estimation (MediaPipe Pose).

## Team Members
- İbrahim Halil Doğan
- Mert Canoğlu
- Cem Baygın
- Cansu Bulut
- Mertalp Ovalı

## Code Style Preferences
- **Language Policy:** All code, comments, docstrings, and documentation MUST be in English.
- **C (core, M1, tools):** C11, `snake_case`, no hidden allocation in `core/`; ESP-IDF conventions in the firmware.
- **C++ (M2, M3):** C++17, only where Qt or OpenCV need it.
- **TypeScript (M4):** Airbnb style guide, functional components with hooks, strict typing.

## Architectural Boundaries
- Keep module boundaries strictly separated.
- Shared calculations and formats live only in `core/` (libkg). The full rules are in `AGENTS.md`.
- The 28-byte binary packet format (`0xAA 0x55` header, 50 Hz streaming) is the canonical hardware-software contract.
- Never add AI, automated bots, or assistant names as contributors or co-authors.
