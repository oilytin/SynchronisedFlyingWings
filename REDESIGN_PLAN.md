# SynchronisedFlyingWings — Ground-Up v2 Redesign Plan

This document is the phased architecture and migration plan for evolving `SynchronisedFlyingWings` from the current v1 codebase into a portable, multi-MCU, multi-radio, air-proven night-flying LED controller and music-sync platform.

> **Status:** Planning document only. Current v1 builds (`receiver_328p` and `transmitter_teensylc`) remain untouched and fully working until each phase is explicitly started.

---

## 1. Goals & Target Hardware

| Target | MCU / Platform | Radio Transport | LED Output | Config UI |
|---|---|---|---|---|
| **Existing Wings (drop-in re-flash)** | **LGT8F328P** (32 MHz, `dbuezas/lgt8fx`, Nano rev2 pinout) & legacy **ATmega328P** | HC-12 (2400 baud, optional boot-time `AT+P5`/`AT+B2400`) | Dual SK9822 strips (BGR, 84 LEDs / 4×21) | 1-button colour menu + EEPROM |
| **Next-Gen Receiver (Prototype & Custom PCB)** | **ESP32-C3** (`ESP32-C3 Super Mini` → `ESP32-C3-MINI-1-N4X` 2-layer PCB) | Swappable **HC-12** or **CC1101** (`Ebyte E07-400MM10S`, SPI, hardware CRC-16) | 5V level-shifted via **74AHCT125** (SK9822, WS2811/WS2812B, 2–3 px tips, or custom zones) | Ground-only Wi-Fi SoftAP web portal + NVS `Preferences` (Wi-Fi completely `OFF` in flight) |
| **Ground Transmitter** | Existing **Teensy LC** (or future ESP32-C3 USB-CDC) | Matches fleet (**HC-12** or **CC1101**) | 7-seg / status LED | USB Serial from single-file HTML Web Sequencer |

### Option B Master / Leader Mode (Air-to-Air Sync Without Ground TX)
- **Strict TX gating:** **Only** an aircraft in **Mode 8 (RC TX PWM Control)** is permitted to transmit over 433 MHz.
- Aircraft in Mode 1 (Wireless Follower) and Modes 2–7 (Standalone) are strictly **listen-only**, guaranteeing zero air-time collisions when flying with a ground transmitter.
- When a Mode 8 leader switches RC PWM slots (filtered by `PwmMapper`'s 12.5% hysteresis), it broadcasts a `Base` command (`target = All`, `leadMs = 0`) and applies it locally; an optional low-rate heartbeat (e.g., every 2–3 s) lets late-booting or packet-dropped followers resync cleanly.

---

## 2. Review of Current Codebase (`include/`, `lib/`, `src/`) vs. v2

The v1 modular refactor already gives us a strong foundation:

| Current Module | What Already Fits v2 | What Changes in v2 |
|---|---|---|
| [include/board_config.h](include/board_config.h) & `include/boards/` | `-DBOARD_*` dispatch and `ModelLayout` preset selection (`nano_rev2.h`, `teensy_lc_tx.h`). | Add `esp32_c3_supermini.h` (and later PCB rev); support both dual-strip clocked (SK9822) and single-line clockless (WS2811/WS2812B) LED setup. |
| [lib/LedPatterns/ModelLayout.h](lib/LedPatterns/ModelLayout.h) | Role-tagged `ZoneDef` (`PortWing`, `StarboardWing`, `PortTip`, `StarboardTip`, `Tail`, `Generic`) and presets for Depron wing, 2-px tips, 3-px tips+tail, and generic strip. | Already v2-ready! `tipAnchor` will reuse `ZoneRole` directly to know which outer pixels to pin on any airframe. |
| [lib/LedPatterns/PatternEngine.h](lib/LedPatterns/PatternEngine.h) | Zero-heap, non-virtual renderer; zone-aware `Fire2012` with independent `heatChannel`s; `nowMs` injected cleanly. | Refactor from single-layer + `prevPacket_` revert into **Two-Layer Renderer (Base + Overlay)** + post-render `minFloor` and `tipAnchor` stage + air-proven pattern set (`0..8` base, `0..3` overlay). |
| [lib/Hc12Protocol/](lib/Hc12Protocol/Hc12Protocol.h) | Clean zero-HAL encoder/parser with marker escaping and non-zero XOR checksum. | Generalise into transport-agnostic `WingProtocol` (`Command` struct with `target`, `layer`, `effect`, `r`, `g`, `b`, `duration`, `leadMs`) + 2-slot `CueScheduler` buffer; keep HC-12 wire framing as one codec alongside raw CC1101 payloads. |
| [lib/PwmMapper/](lib/PwmMapper/PwmMapper.h) | Zero-HAL calibration, divide-by-zero-safe mapping, fixed 12.5% hysteresis LUT, calibration keep-alive return value. | Ready as-is! |
| [lib/WingHal/](lib/WingHal/) | `Button.h` (zero-HAL debouncer), `Hc12Link.h`, `PwmInput_Avr.cpp`, `SettingsStore_Eeprom.cpp`. | Add `RadioTransport` interface (`Hc12Transport` with optional boot `AT+P5`/`AT+B2400` + `Cc1101Transport` SPI driver), `PwmInput_Esp32.cpp`, and `SettingsStore_Nvs.cpp`. |
| [src/receiver/main.cpp](src/receiver/main.cpp) | Thin entrypoint, 120 FPS loop, improved 1-button menu with layout-aware display & save flash. | Wire into `CueScheduler`, 2-layer `PatternEngine`, local `tipAnchor`/`minFloor` settings (`"ls5"` schema), Mode 8 leader broadcast, and (on ESP32-C3) ground-only Web Config Portal. |
| [src/transmitter/main.cpp](src/transmitter/main.cpp) | Thin Teensy LC USB→HC-12 bridge with 7-seg display. | Upgrade host serial framing to forward v2 `Command` packets (including `layer`, `duration`, `leadMs`) from the HTML Web Sequencer over `RadioTransport`. |

---

## 3. Two-Layer Renderer Architecture

Replace the current single-layer `activePacket_` / `prevPacket_` + fault-red fallback with two independent layers evaluated in a fixed pipeline every frame (120 FPS):

```
1. Base Layer (persistent)      -> renders active background effect into leds[]
2. Night Floor (minFloor 0-35%) -> ensures dark/fading base pixels never vanish into black sky
3. Wingtip Anchor (tipAnchor)   -> pins outermost 3-4 tip pixels (Off / Red+Green Nav / White)
4. Overlay Layer (timed hit)    -> if (nowMs < overlayEndMs_), draws beat hit on top (briefly
                                   overriding base & anchors; auto-restores when timer expires)
5. FastLED.show()               -> pushes frame to physical strips (with power limiter)
```

### Why this is cleaner
- **No state copying or revert bugs:** Receiving two flashes or strobes back-to-back simply updates `overlayCmd_` and `overlayEndMs_ = nowMs + durationMs`; the Base Layer underneath is untouched.
- **Zero heap / zero virtuals:** Both `baseCmd_` and `overlayCmd_` are tiny plain structs inside `PatternEngine` (~16 bytes total).
- **Natural anchor restoration:** Because `tipAnchor` is drawn every frame right before the Overlay Layer, beat hits punch cleanly across the whole wing and wingtip orientation markers reappear the instant the overlay finishes (or smoothly as Snap-Fade decays).

---

## 4. Air-Proven Pattern Library

Trim visually muddy effects (e.g. fast glitter/juggle speckles that blur at 100 m) and focus on high-contrast, readable night-flying patterns:

### Base Layer (`layer = 0`, persistent)
| ID | Effect | Visual Behaviour & Parameters (`r, g, b` / speed / palette) |
|---:|---|---|
| `0` | **Solid** | High-saturation solid fill (`r, g, b`). |
| `1` | **Pulse / Breathe** | Smooth sine breath between 40% and 100% brightness in (`r, g, b`) — never goes fully dark. |
| `2` | **Confetti** | Colourful pops fading cleanly to pure black by default (`minFloor = 0`); pilots wanting a dim night silhouette enable local `minFloor`. |
| `3` | **Twinkle / Shimmer** | Dual-tone smooth fade-up/fade-down shimmer across zones. |
| `4` | **Two-Tone Split** | Crisp Left/Right (Port vs. Starboard) or Root/Tip two-colour split using `ModelLayout` roles. |
| `5` | **Wide Sweep / Comet** | High-visibility 6–8 LED glowing bar sweeping across the wing (scales down cleanly on small strips). |
| `6` | **Fire** | Zone-aware Fire2012 with independent left/right `heatChannel`s and selectable palettes (**Classic**, **Ice**, **Plasma**) for high-energy bursts. |
| `7` | **BPM Waves** | Wide, high-contrast rhythmic colour stripes. |
| `8` | **Nav / Orientation** | Steady role-aware aviation nav lights (Red Port, Green Starboard, White centre/tail). |

### Overlay Layer (`layer = 1`, timed one-shot)
| ID | Overlay | Behaviour & Typical Duration |
|---:|---|---|
| `0` | **None** | Clears any active overlay immediately. |
| `1` | **Hard Flash** | Full-brightness solid colour (`r, g, b`) for `100–250 ms`, then instant return to Base. |
| `2` | **Snap-Fade Flash** | Instant peak in (`r, g, b`) followed by smooth exponential decay over `250–500 ms` blending back into Base. |
| `3` | **Burst Strobe** | High-contrast on/off strobe in (`r, g, b`), strictly capped to `500–2000 ms`. |

---

## 5. Local Pilot Accessibility Settings (Per-Aircraft, Not Sent Over Radio)

Stored locally in **EEPROM** (LGT8F328P / ATmega328P) or **NVS `Preferences`** + **Web Portal** (ESP32-C3), so each pilot can tune visibility to their own eyes without changing the shared show sequence:

1. **`tipAnchor` (Wingtip Anchor Mode)**
   - `0` = **Off** (full artistic show look)
   - `1` = **Nav** (outermost 3–4 LEDs on `PortWing`/`StarboardWing`, or `PortTip`/`StarboardTip`, pinned to steady Red left / Green right)
   - `2` = **High-Contrast White** (outermost 3–4 tip LEDs pinned to steady White)
   - Overlays briefly override anchors on beat hits and restore them automatically when the overlay expires.
2. **`minFloor` (Variable Night Floor, `0–35%`)**
   - Applied after rendering the Base Layer so fading/dark effects (Confetti, Twinkle, Pulse, Comet trails) never drop below the pilot's minimum silhouette brightness against a dark sky.

> **EEPROM Schema Note (`"ls4"` → `"ls5"`):** Removing the redundant 27-byte `pwmLut[9][3]` array from EEPROM (since `PwmMapper::configure()` recomputes it in <1 ms at boot) frees plenty of room for `tipAnchor` and `minFloor` while shrinking the stored struct from 39 bytes to ~14 bytes.

---

## 6. Unified Transport-Agnostic Protocol & Pre-Scheduled Beat Sync (`leadMs`)

### Logical `Command` Struct (8 Bytes)
A single compact payload works identically over both **HC-12** and **CC1101**:

| Field | Size | Encoding / Notes |
|---|---:|---|
| `target` | 1 B | `0` = All, `1–8` = Wing ID, `10` = Even, `11` = Odd (`wingId % 2 + 10`, locked canonical v2 mapping) |
| `layer` | 1 B | `0` = Base (persistent), `1` = Overlay (timed) |
| `effect` | 1 B | Base ID (`0..8`) or Overlay ID (`0..3`) |
| `r`, `g`, `b` | 3 B | Primary RGB colour (or palette/speed parameters for palette effects) |
| `duration` | 1 B | Overlay duration / effect speed in `10 ms` units (`0` = default, `1..255` = `10..2550 ms`) |
| `lead` | 1 B | Pre-schedule delay (`leadMs`) in `10 ms` units (`0` = immediate, `1..250` = `10..2500 ms`; e.g. `15` = `150 ms`) |

> **Canonical Even/Odd Mapping (Locked):** `10 = Even`, `11 = Odd` (`wingId % 2 + 10`) is locked across v2 TX, RX, and the Web Sequencer, matching v1.

### Transport Framing
- **HC-12 (`Hc12Transport`, 2400 baud):**
  - Framed with `0x82` start marker + marker-escaped 8-byte `Command` + 1-byte salt/seq + 2-byte split checksum (each byte `<= 128`, never colliding with `0x82`/`0x83`) + `0x83` end marker = **13 bytes (~54 ms airtime at 2400 baud)**.
  - Optional boot-time AT configuration (`AT+P5`, `AT+B2400`) via `Hc12Link::setCommandMode(true)` with datasheet settle delays.
- **CC1101 (`Cc1101Transport`, Ebyte E07-400MM10S over SPI):**
  - Uses CC1101 hardware preamble, sync word, packet length, and **hardware CRC-16** around the raw 8-byte `Command` (**~3–5 ms airtime** at 38.4 kbps GFSK, zero marker escaping needed).

### Pre-Scheduled Beat Sync (`leadMs`) & Pending Cue Buffer
- **How it avoids RTC/GPS clock sync:** The ground player transmits a cue early by `leadMs + transportLatencyMs` (e.g. `150 ms` lead + `~54 ms` HC-12 airtime = sent `204 ms` before the musical beat). Each aircraft timestamps arrival (`rxMs = millis()`) and schedules execution at `executeAtMs = rxMs + leadMs`. Because all aircraft receive the broadcast simultaneously, they all fire in tight lockstep without needing absolute clocks.
- **Receiver `CueScheduler` (2-slot static buffer, ~26 B RAM, zero heap):**
  - `leadMs == 0` → apply immediately to Base or Overlay layer.
  - `leadMs > 0` → enqueue `{ Command cmd, uint32_t executeAtMs, bool occupied }` into a 2-slot buffer so a pre-scheduled beat hit does not prematurely overwrite the currently running pattern.
  - Checked at the start of every 120 FPS frame in `loop()`; when `nowMs >= executeAtMs`, the cue fires and frees its slot.

---

## 7. Sequencing & PlatformIO Build Environments

### Lightweight Single-File HTML Web Sequencer (`tools/sequencer.html`)
- **Zero-install, runs offline** in Chrome/Edge using the **Web Serial API** directly to the Teensy LC (or ESP32-C3) ground transmitter.
- **Workflow:** Load an MP3/WAV track → **Tap-to-Beat** to drop beat markers → place named cues from dropdown presets (e.g. *"All Red Snap-Fade 300ms"*, *"Odd Ice Fire"*, *"Even White Burst Strobe"*) — no manual numeric channel entry like xLights.
- **Automatic pre-scheduling:** During playback, dispatches cues early by `leadMs + radioOffsetMs` so beat hits land dead-on with the music.
- **Show files:** Save/load sequences as readable `.json` files + live manual "Test Fire" pad for bench/preflight checks.

### Planned `platformio.ini` Environments
- Keep existing `[env:receiver_328p]` (`nanoatmega328`, `-DBOARD_NANO_REV2`) intact.
- Keep existing `[env:transmitter_teensylc]` (`teensylc`, `-DBOARD_TEENSY_LC_TX`) intact.
- **Add `[env:receiver_lgt8f328p]`:**
  - `platform = lgt8f` (PlatformIO wrapper for `dbuezas/lgt8fx`), `board = LGT8F328P`, `board_build.f_cpu = 32000000L`, `-DBOARD_NANO_REV2`.
- **Add `[env:esp32_c3_rx]` (stub → full in Phase 4):**
  - `platform = espressif32`, `board = esp32-c3-devkitm-1` (Super Mini compatible pinout via `include/boards/esp32_c3_supermini.h`), `74AHCT125` LED output, SPI CC1101 (`E07-400MM10S`), NVS `Preferences`, and ground-only Wi-Fi SoftAP setup portal.

---

## 8. Phased Migration Checklist

### Phase 1 — LGT8F328P Environment & Bench Verification
- [x] Add `[env:receiver_lgt8f328p]` (`platform = lgt8f`, `32 MHz`, `-DBOARD_NANO_REV2`) and stub `[env:esp32_c3_rx]` to `platformio.ini` while keeping `receiver_328p` and `transmitter_teensylc` green.
- [ ] Verify `PwmInput_Avr.cpp` (`micros()` pulse accuracy at 32 MHz) and `SettingsStore_Eeprom.cpp` (LGT8F328P flash-emulated EEPROM persistence) on real LGT8F328P hardware indoors.
- [x] Add optional boot-time HC-12 AT-mode config helper (`AT+P5` / `AT+B2400`) to `WingHal/Hc12Link.h` and verify reliable transparent-mode recovery.

### Phase 2 — Two-Layer Renderer, Air-Proven Patterns & Local Accessibility
- [x] Refactor `lib/LedPatterns/PatternEngine` into persistent **Base Layer** (`0..8`) + timed **Overlay Layer** (`0..3`), removing `prevPacket_` / fault-red fallback.
- [x] Implement the 9 air-proven Base effects (Solid, Pulse, Confetti fading cleanly to black, Twinkle, Two-Tone Split, Wide Sweep, multi-palette Fire, BPM Waves, Nav) and 3 timed Overlays (Hard Flash, Snap-Fade Flash, Burst Strobe).
- [x] Implement post-render **`minFloor`** (`0–35%`, default `0%`) and role-aware **`tipAnchor`** (`Off` / `Nav` / `White`) right before `FastLED.show()`.
- [x] Upgrade receiver config struct to `"ls5"` (drop persisted `pwmLut`, add `tipAnchor` & `minFloor`) and expose local adjustment on the Nano menu.
- [x] Verify ATmega328P / LGT8F328P RAM stays comfortably under 60% and zero compiler warnings.

### Phase 3 — Unified v2 Protocol, `leadMs` Cue Buffer & Option B Leader Mode
- [ ] Extract transport-agnostic `lib/WingProtocol/` (`Command` struct with locked `10 = Even, 11 = Odd`, HC-12 framing codec, 2-slot `CueScheduler`).
- [ ] Introduce `WingHal/RadioTransport.h` interface and wrap HC-12 as `Hc12Transport`.
- [ ] Wire `CueScheduler` into `src/receiver/main.cpp` for `leadMs` pre-scheduled beat execution.
- [ ] Implement **Option B Leader Mode**: broadcast `Base` commands (and optional low-rate resync heartbeat) **only** when in Mode 8 (RC PWM), keeping Modes 1–7 strictly silent on TX.
- [ ] Update `src/transmitter/main.cpp` to speak the v2 `Command` format over USB Serial ↔ HC-12.

### Phase 4 — ESP32-C3 Super Mini + CC1101 + Ground-Only Web Config Portal
- [ ] Add `include/boards/esp32_c3_supermini.h` (SPI pins for `Ebyte E07-400MM10S`, `74AHCT125` 5V LED pin(s), RC PWM input, button).
- [ ] Implement `WingHal/PwmInput_Esp32.cpp` (RMT RX or `IRAM_ATTR` ISR) and `WingHal/SettingsStore_Nvs.cpp` (`Preferences`).
- [ ] Implement `WingHal/Cc1101Transport` (SPI, hardware sync word + CRC-16, high air-rate).
- [ ] Build the ground-only Wi-Fi SoftAP setup portal (configure Wing ID, Mode, Brightness, `tipAnchor`, `minFloor`, PWM calibration, and model layout; strictly `WiFi.mode(WIFI_OFF)` during flight).
- [ ] Bench-test mixed/clean transitions between HC-12 and CC1101 transports and prepare pinout lock for the `ESP32-C3-MINI-1-N4X` 2-layer PCB.

### Phase 5 — Single-File HTML Local Web Sequencer
- [ ] Create `tools/sequencer.html` (offline single-file HTML/JS with Web Audio playback, Tap-to-Beat timeline, named cue presets, JSON show save/load, and Web Serial TX).
- [ ] Calibrate `leadMs + transportOffsetMs` against both HC-12 (2400 baud) and CC1101 links and validate multi-wing beat alignment on the bench and at night flying.
