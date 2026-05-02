# LBPMatcher

Library for ESP32 to store and compare LBP histograms (256 bins) using Chi-square distance.

## Features

- Histogram comparison (Chi-square)
- Automatic normalization
- Storage backends:
  - RAM
  - SPIFFS
  - NVS
- Metadata support (name, category, confidence)
- Designed for embedded systems (no dynamic memory)

## Installation

### Arduino IDE
1. Download ZIP
2. Sketch → Include Library → Add .ZIP Library

### PlatformIO
```ini
lib_deps =
    https://github.com/KeyFacerf/LBPMatcher.git