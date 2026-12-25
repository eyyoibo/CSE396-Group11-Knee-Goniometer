# Contributing Guidelines

This document outlines the development workflow, coding standards, branch conventions, and testing requirements for contributors to the **Dual-Encoder Wireless Knee Goniometer & Markerless Pose Estimation Comparison System**.

---

## 1. Development Workflow

1. Select an open issue from [GitHub Issues](https://github.com/eyyoibo/CSE396-Group11-Knee-Goniometer/issues) or create a new one.
2. Create a dedicated feature branch from `main` following our branch naming standards.
3. Write clean, self-documenting code and ensure all automated tests pass.
4. Submit a Pull Request (PR) referencing the issue.
5. Obtain review approval from at least one teammate before merging.

---

## 2. Branch Naming Standards

Branch names must clearly indicate the target module and scope of work:

```text
<type>/<module>/<short-description>
```

### Types
* `feature/`: New capability or component
* `fix/`: Bug resolution
* `refactor/`: Code reorganization without functional alteration
* `test/`: Adding or updating test suites
* `docs/`: Documentation additions or modifications

### Examples
```bash
feature/m1/pcnt-interrupt-handler
feature/m2/sliding-rmse-calculator
feature/m3/landmark-filter
feature/m4/bluetooth-service-stubs
fix/m2/chart-time-axis
docs/architecture-synchronization-diagram
```

---

## 3. Commit Message Standards

Prefix every commit with the module tag:

| Tag | Scope |
|:---|:---|
| `[M1]` | Module 1: ESP32 Firmware & Hardware Signal Processing |
| `[M2]` | Module 2: Desktop GUI & RMSE Analysis |
| `[M3]` | Module 3: Computer Vision & MediaPipe Pose Estimation |
| `[M4]` | Module 4: Mobile Application |
| `[CORE]` | libkg, packet and file formats |
| `[TOOLS]` | Console tools, `run/` scripts |
| `[DOCS]` | Documentation, protocols, diagrams |
| `[CI]` | GitHub Actions, build configurations, linting rules |

### Example Commit Messages
```bash
git commit -m "[M1] Implement 4x quadrature PCNT hardware counter configuration"
git commit -m "[M2] Add circular buffer to sliding window RMSE calculator"
git commit -m "[M3] Implement vector dot product knee angle calculation"
git commit -m "[M4] Add AngleGauge SVG dial component"
git commit -m "[CORE] Add CRC-16/CCITT verification to the packet decoder"
```

---

## 4. Pre-PR Verification & Testing

Before submitting a Pull Request, verify that all linters and tests pass locally:

### C and C++ (libkg, Modules 1 to 3, tools)
```bat
run\build_native.bat                          :: Windows
```
```bash
cmake --preset linux && cmake --build --preset linux && ctest --preset linux
```

### Firmware Subsystem (Module 1)
```bash
cd module1_hardware_encoder
pio run
```

### Mobile Subsystem (Module 4)
```bash
cd module4_mobile_app
npm run verify
```

---

## 5. Code Style Guidelines

* **Language Policy:** All identifiers (functions, variables, classes, constants), file names, and comments MUST be in **English**.
* **C:** C11, `snake_case`, public names of libkg start with `kg_`. Firmware follows the Espressif conventions.
* **C++:** C++17, only where Qt or OpenCV need it. Warnings are errors.
* **Boundaries:** [`AGENTS.md`](AGENTS.md), section 3.
* **TypeScript / React:** Follow Airbnb style guide. Prefer functional components with hooks.
* **No AI Attribution:** Never add AI assistants, chatbots, or automated generation tags as co-authors or contributors. All work is authored by project team members.
