# IOT Surveillance System

## Overview

This project implements a distributed IoT surveillance system using ESP32-based cameras and a central controller. The system is designed for local network operation, providing real-time camera discovery, live streaming, motion-triggered email alerts, and a web-based dashboard for monitoring and management.

## Features

- **ESP32 Camera Firmware**

  - Broadcasts its presence and status via UDP to the local network.
  - Hosts a web interface for live video streaming and flashlight control.
  - Detects motion (via sensor input) and can send email alerts with photo attachments.
  - Periodically announces battery status and network details.
- **Controller Firmware**

  - Listens for camera broadcasts and maintains a live registry of available cameras.
  - Serves a web dashboard (with authentication) showing all discovered cameras, their status, battery level, and last-seen time.
  - Provides links to each camera’s web interface for direct control and streaming.
  - Stores Wi-Fi and dashboard credentials securely in flash (NVS).
- **Web Dashboard**

  - Modern, responsive UI for monitoring all cameras.
  - Displays camera status (online/offline), battery, IP, and last seen time.
  - Allows secure access via HTTP Basic Auth.
- **Camera Mock Utility**

  - Python script to simulate multiple cameras for development and testing.
  - Broadcasts fake camera announcements and serves minimal HTTP pages.

## Architecture

- **ESP32 Camera**: Runs firmware in `src/camera/`, broadcasts UDP packets (see `CameraAnnouncement` struct in `lib/common/protocol.h`), and serves a web UI for streaming and control.
- **Controller**: Runs firmware in `src/controller/`, listens for UDP broadcasts, serves the dashboard from `data/`, and manages authentication and camera registry.
- **Shared Protocol**: Defined in `lib/common/protocol.h` for consistent communication between devices.
- **Mock Cameras**: `mock/camera_mock.py` for simulating cameras on the network.

## Getting Started

### Prerequisites

- PlatformIO (for building/flashing ESP32 firmware)
- ESP32 DevKit (controller) and ESP32-CAM (camera)
- Python 3 (for mock utility)

### Building & Flashing

- Edit `platformio.ini` to configure environments (`controller` or `camera`).
- Flash the controller: `pio run -e controller -t upload && pio run -e controller -t uploadfs`
- Flash the camera: `pio run -e camera -t upload`

### Running the Mock Camera

```sh
python3 mock/camera_mock.py --count 3
```

## Limitations

- **Funcionality**: When TLS encryption is enabled, the streaming server might not work properly
- **Security**: HTTP Basic Auth is used for the dashboard; no HTTPS by default (can be enabled).
- **Battery reporting**: Only a stub in firmware; real battery measurement must be implemented.

## File Structure

- `src/camera/` – ESP32-CAM firmware
- `src/controller/` – Controller firmware
- `lib/common/` – Shared protocol and helpers
- `data/` – Dashboard web UI (served by controller)
- `mock/` – Camera mock utility (Python)
