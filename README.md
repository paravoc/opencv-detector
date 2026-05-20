# OpenCV Detector

Desktop C++23 surveillance prototype with face detection, lightweight recognition, event logging, PostgreSQL storage, and practical anti-spoofing checks for photos and phones.

The repository is intentionally published with a clean demo configuration: no real camera IP addresses, no personal watchlist photos, and no private documents. Demo faces and video are generated locally.

![Dashboard overview](docs/images/dashboard-overview.svg)

## Features

- Qt6 Widgets desktop dashboard for multiple video sources.
- OpenCV-based face detection and lightweight face embedding.
- PostgreSQL storage with optional pgvector similarity search.
- Unknown and recognized event snapshots.
- Anti-spoofing ensemble:
  - MiniFASNetV2 + MiniFASNetV1SE ONNX liveness models.
  - Flat display/photo carrier detector around the face.
  - Screen rectangle heuristics.
  - YOLOX `cell phone` detector for visible phones.
- CMake + vcpkg build setup.

## Anti-Spoofing Pipeline

![Anti-spoofing pipeline](docs/images/anti-spoofing-pipeline.svg)

The replay-protection logic combines model inference and geometry checks. A face can be blocked when any strong signal appears: model spoof score, face inside a flat display/photo carrier, screen rectangle, or phone object detection. Details and tuning notes are in [docs/ANTI_SPOOFING.md](docs/ANTI_SPOOFING.md).

## Architecture

![Architecture](docs/images/architecture.svg)

Main modules:

- `src/app` - startup, paths, application bootstrap.
- `src/core` - configuration and domain models.
- `src/infrastructure` - YAML/legacy JSON config loader and watchlist loader.
- `src/recognition` - face detection, recognition, anti-spoofing, phone/display checks.
- `src/video` - per-camera worker with reconnection logic.
- `src/services` - snapshots and surveillance orchestration.
- `src/storage` - PostgreSQL repository.
- `src/ui` - Qt6 dashboard and dialogs.

## Repository Layout

```text
.
|-- CMakeLists.txt
|-- CMakePresets.json
|-- assets/
|   |-- models/          # bundled OpenCV/ONNX models
|   `-- styles/          # Qt stylesheet
|-- config/
|   |-- app_config.yaml  # public demo config
|   `-- app_config.http.example.json
|-- data/
|   |-- samples/         # generated demo video goes here
|   `-- watchlist/       # generated demo profile goes here
|-- database/
|-- docs/
|-- scripts/
`-- src/
```

## Build

Requirements:

- Windows 10/11
- Visual Studio 2026 Build Tools or Community with C++ workload
- CMake 3.26+
- vcpkg
- PostgreSQL client/server if database bootstrap is needed

Set `VCPKG_ROOT` to your vcpkg checkout:

```powershell
$env:VCPKG_ROOT = "C:\path\to\vcpkg"
cmake --preset windows-vcpkg-debug
cmake --build --preset build-debug
```

Release build:

```powershell
$env:VCPKG_ROOT = "C:\path\to\vcpkg"
cmake --preset windows-vcpkg-release
cmake --build --preset build-release
```

## Run Demo

The demo generator creates synthetic non-personal portraits, a watchlist profile, and a short demo video.

```powershell
$env:VCPKG_ROOT = "C:\path\to\vcpkg"
.\scripts\run_demo.ps1 -Configuration Release
```

To bootstrap PostgreSQL as well:

```powershell
.\scripts\run_demo.ps1 -Configuration Release -BootstrapDatabase -AdminUser postgres -AdminPassword postgres
```

The default config uses:

- `data/samples/demo_faces.avi`
- `data/watchlist/Lena_Demo`, generated locally
- database `opencv_detector`

## Camera Configuration

Public config is in [config/app_config.yaml](config/app_config.yaml). It contains a demo video and a disabled local webcam.

For HTTP cameras, copy [config/app_config.http.example.json](config/app_config.http.example.json), replace host and credentials locally, and do not commit real passwords.

## Models

Bundled model files:

- `haarcascade_frontalface_default.xml`
- `MiniFASNetV2.onnx`
- `MiniFASNetV1SE.onnx`
- `object_detection_yolox_2022nov_int8.onnx`
- optional OpenCV Zoo face models

Third-party model notes are listed in [docs/THIRD_PARTY_NOTICES.md](docs/THIRD_PARTY_NOTICES.md).

## Notes

- A single RGB camera cannot guarantee perfect liveness protection against every replay attack. The project uses a strict multi-signal approach suitable for a diploma prototype.
- Runtime snapshots and generated demo videos are ignored by git.
- Real watchlist photos should stay local in `data/watchlist/<person>/`.
