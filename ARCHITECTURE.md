# Project Architecture (Plain-English Guide)

If you are used to single-file Arduino `.ino` sketches, PlatformIO organizes the exact same code into smaller, focused files so the **receiver** (Nano on the aircraft) and **transmitter** (Teensy LC on the ground) can share code and easily support new boards or LED layouts later.

---

## How PlatformIO Replaces a Single `.ino` Sketch

In the Arduino IDE, everything lives in one `.ino` file and you pick your board from the Tools menu. In PlatformIO:

- **`platformio.ini`** is the build recipe. It defines two build targets ("environments"):
  - `receiver_328p` — compiles `src/receiver/main.cpp` for an Arduino Nano (ATmega328P) and passes `-DBOARD_NANO_REV2`.
  - `transmitter_teensylc` — compiles `src/transmitter/main.cpp` for a Teensy LC and passes `-DBOARD_TEENSY_LC_TX`.
- **`src/receiver/main.cpp`** and **`src/transmitter/main.cpp`** are the two sketches. Just like a `.ino` file, each has a `setup()` and `loop()`, except `#include <Arduino.h>` is written explicitly at the top (the Arduino IDE used to hide that for you).
- **`include/`** holds board-specific pin numbers and hardware settings. Instead of editing `#define` lines in `main.cpp` when you move to a new board, you add a new header under `include/boards/` and select it in `platformio.ini`.
- **`lib/`** holds your own reusable modules. PlatformIO automatically finds and compiles anything in `lib/` when `main.cpp` `#include`s its `.h` file—just like installing an Arduino library, except the code lives right inside your project.

---

## Folder & Library Map

- **`include/board_config.h`** & **`include/boards/`** — Maps `-DBOARD_NANO_REV2` or `-DBOARD_TEENSY_LC_TX` from `platformio.ini` to the right pinout, serial port, LED chipset, power limit, and model layout preset.
- **`lib/Hc12Protocol/`** — Defines the 10-byte HC-12 wireless packet format (start/end markers `0x82`/`0x83`, 2400 baud, wing addresses, pattern IDs, marker escaping, non-zero XOR checksum encoder, and byte-by-byte receiver parser).
- **`lib/ColorUtils/`** (`ColorStepper`) — Shared color helper used by both TX and RX to step through rainbow hues or pick random FastLED colors without duplicating code.
- **`lib/PwmMapper/`** — Turns raw RC receiver pulse widths (microseconds) into stable switch/slider positions (`0..7`) using stick calibration, safe range clamping, and 12.5% hysteresis so jitter never flickers between modes.
- **`lib/WingHal/`** — Hardware Abstraction Layer ("HAL"): small wrappers around hardware-specific features (`Button` software debouncer, `PwmInput` interrupt pulse timer, `SettingsStore` EEPROM read/write, and `Hc12Link` serial + SET pin wrapper) so the rest of the code stays portable to other MCUs like ESP32 or RP2040.
- **`lib/LedPatterns/`** — Role-tagged `ModelLayout` presets (Depron flying wing, 2-LED wingtips, 3-LED wingtips + tail, generic strip) and `PatternEngine`, which renders every LED animation and manages pattern timers/state with zero heap allocation.

---

## Data Flow

### Receiver (`src/receiver/main.cpp` — Aircraft)
1. **Inputs**:
   - **Button** (`WingHal/Button`) polls D9 for debounced short/long presses to open and edit the 4-colour LED menu.
   - **HC-12 Radio** (`WingHal/Hc12Link` -> `Hc12Protocol/Parser`) reads bytes from hardware `Serial` at 2400 baud, checks framing + XOR checksum, and filters packets matching this wing's ID, All (`0`), Even (`10`), or Odd (`11`).
   - **RC PWM Input** (`WingHal/PwmInput` -> `PwmMapper`) measures D2 pulse width via a `CHANGE` interrupt and maps it through the calibrated hysteresis table into a switch index (`0..7`).
   - **EEPROM** (`WingHal/SettingsStore`) loads saved Wing ID, Mode, Brightness, PWM divisions, and stick calibration at boot, and saves changes when the menu times out.
2. **Decision (`loop()` at 120 FPS)**:
   - If the menu is open, render the menu indicator LEDs (or blink-count on `< 8`-LED models) and run PWM calibration on Menu 3.
   - Otherwise, select the active pattern based on the saved Mode (Wireless with panic-mode override on PWM slot `0`, Standalone presets, or RC PWM switch modes).
3. **Output**:
   - **`LedPatterns/PatternEngine`** writes RGB pixels into the `leds[]` array using the active `ModelLayout` zones.
   - **`FastLED.show()`** pushes `leds[]` out to the physical LED strips (respecting brightness and 5V/2A power limit).

### Transmitter (`src/transmitter/main.cpp` — Ground)
1. **Host Input**: Reads 8-byte commands from USB `Serial` (9600 baud) and checks their XOR checksum to skip duplicate or zero-checksum frames.
2. **Button Input**: Polls `WingHal/Button` on D3 to view or change `totalArrows` (1–8) for individual wing cycling.
3. **Processing**: Translates host target mode (individual / all / toggle / odd / even) and expands host-only color modes (`10` rainbow step, `11` random color) via `ColorStepper` into solid RGB packets.
4. **Radio Output & Display**: `Hc12Protocol::encode()` wraps the packet with markers, a non-zero-checksum random salt, and a split XOR checksum; `WingHal/Hc12Link` transmits the 10-byte frame over `Serial1` (2400 baud), while the 7-segment display shows either the last target ID or `totalArrows`.
