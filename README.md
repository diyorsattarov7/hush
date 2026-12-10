# Hush

A self-hosted, privacy-first video doorbell.

## Features

- Live video streaming
- Two-way audio
- Motion and person detection
- Infrared night vision
- Local video recording
- Push notifications
- Native iOS application
- No subscriptions or cloud dependencies for core functionality

## Hardware

- Raspberry Pi 4 Model B (4 GB)
- Raspberry Pi Camera Module 3 Wide NoIR
- Infrared LED illuminator
- Passive infrared (PIR) motion sensor
- Microphone and speaker
- Doorbell push button
- Rechargeable battery pack

## Software

| Component | Technology |
| --- | --- |
| Device | C++23, FFmpeg, libdatachannel |
| Server | C++23, Beauty, Boost |
| Client | Swift, SwiftUI, WebRTC |
| Database | SQLite |
| Logging | spdlog |
| Build system | CMake, Ninja |

## Status

Under active development.
