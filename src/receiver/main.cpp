// =============================================================================
// Aircraft Receiver Entrypoint (src/receiver/main.cpp)
// =============================================================================
// Think of this file as the `.ino` sketch for the Arduino Nano on the aircraft.
// Instead of putting all pin numbers, radio parsing, PWM math, EEPROM code, and
// LED animations in one huge file, this file wires together our modules:
//
//   - include/board_config.h -> selects pinout & LED layout (nano_rev2.h)
//   - lib/WingHal/           -> Button, PwmInput (ISR), SettingsStore, Hc12Link
//   - lib/Hc12Protocol/      -> 10-byte HC-12 wireless frame parser & addressing
//   - lib/PwmMapper/         -> RC stick calibration & hysteresis switch selector
//   - lib/ColorUtils/        -> ColorStepper for rainbow/random color stepping
//   - lib/LedPatterns/       -> PatternEngine & ModelLayout LED animations
//
// See ARCHITECTURE.md in the project root for the big-picture overview.
// =============================================================================

#include <Arduino.h>
#include <FastLED.h>

#include "board_config.h"
#include <Button.h>
#include <ColorStepper.h>
#include <Hc12Link.h>
#include <Hc12Protocol.h>
#include <PatternEngine.h>
#include <PwmInput.h>
#include <PwmMapper.h>
#include <SettingsStore.h>

// An anonymous `namespace { ... }` makes everything inside it private to this
// file (like marking global variables and helper functions `static` in C).
namespace {

// Menu & button timing constants
constexpr uint32_t kMenuTimeoutMs = 3000UL;   // Auto-save & exit after 3 s idle
constexpr uint32_t kSaveFlashMs = 100UL;      // Brief white flash confirming save
constexpr uint32_t kMenuBlinkOnMs = 150UL;    // Blink-count ON time (for < 8 LEDs)
constexpr uint32_t kMenuBlinkPeriodMs = 300UL;// 150 ms on + 150 ms off per blink
constexpr uint32_t kMenuBlinkPauseMs = 600UL; // Gap between blink-count cycles
constexpr uint8_t kMenuMinBrightness = 128;   // Minimum readable menu brightness

constexpr uint16_t kButtonDebounceMs = 50;    // Software debounce for tact switch
constexpr uint16_t kButtonLongPressMs = 850;  // Hold time to advance menu page

// Version tag stored at the start of EEPROM so blank/older chips load defaults.
constexpr char kConfigVersion[4] = "ls4";

// Explicit RGB color for each of the 4 menu pages (easier to distinguish outdoors
// than evenly spaced HSV hues).
const CRGB kMenuColors[4] = {
  CRGB::Red,     // Menu 0: Wing ID (1-8)
  CRGB::Yellow,  // Menu 1: Operating mode (1-8)
  CRGB::Blue,    // Menu 2: Brightness (1-8)
  CRGB::Purple,  // Menu 3: PWM divisions (1-8) & stick calibration
};

// EEPROM settings layout (kept byte-for-byte compatible with existing boards):
//   settings[0]: wing ID 1-8 (Red)
//   settings[1]: mode (1 = wireless control, 2-7 = standalone, 8 = RC PWM) (Yellow)
//   settings[2]: brightness 1-8 (Blue)
//   settings[3]: PWM divisions 1-8 (Purple)
struct StoreStruct {
  char version[4];
  uint8_t settings[4];
  uint16_t pwmLowVal;
  uint16_t pwmHighVal;
  uint8_t pwmLut[pwm_mapper::kLutRows][3];
};

// Default settings used only if EEPROM does not yet contain "ls4".
StoreStruct storage = {
  {'l', 's', '4', '\0'},
  {1, 1, 8, 3},
  pwm_mapper::kDefaultCenterUs,
  pwm_mapper::kDefaultCenterUs,
  {}
};

// Global LED pixel buffer sized automatically from the active board's ModelLayout,
// plus the PatternEngine that draws every animation into `leds[]`.
CRGB leds[board::kModelLayout.totalLeds];
led_patterns::PatternEngine patterns(leds, board::kModelLayout);

// Hardware drivers (WingHal) and portable logic modules wired to board_config.h
wing_hal::PwmInput pwmInput;
wing_hal::SettingsStore settingsStore(board::kEepromConfigStart);
wing_hal::Hc12Link hc12Link(BOARD_HC12_SERIAL, board::kHc12SetPin);
wing_hal::Button button(kButtonDebounceMs, kButtonLongPressMs);
hc12::Parser hc12Parser;
pwm_mapper::PwmMapper pwmMapper;
color_utils::ColorStepper colorStepper;

// Menu & save-confirmation state machine variables
uint32_t lastMenuMillis = 0;   // Timestamp of last button press or stick move
uint32_t menuBlinkStartMs = 0; // Resets blink-count phase when value changes
uint32_t saveFlashStartMs = 0; // Timestamp when the 100 ms white save flash began
bool buttonLatch = false;      // True while the 4-colour config menu is open
bool saveFlashActive = false;  // True during the brief white "saved" flash
uint8_t menuIndex = 0;         // Active menu page (0=Red, 1=Yellow, 2=Blue, 3=Purple)

// Maps stored brightness setting (1..8) to FastLED's 0..255 brightness range (31..255).
uint8_t configuredBrightness() {
  return static_cast<uint8_t>(storage.settings[2] * 32 - 1);
}

// Drains any waiting bytes from the HC-12 serial port into the packet parser.
// When a valid frame arrives that addresses this wing (ID, All, Even, or Odd),
// hand it to PatternEngine.
void pollHc12() {
  while (hc12Link.available() > 0) {
    hc12::Packet incoming;
    if (hc12Parser.feed(static_cast<uint8_t>(hc12Link.read()), incoming)) {
      if (hc12::matchesAddress(incoming.address, storage.settings[0])) {
        patterns.setHc12Packet(incoming);
      }
    }
  }
}

// 1-button menu state machine:
//   - From idle (menu closed): either short or long press opens Menu 0 (Red)
//     without changing any setting, so you can safely inspect your Wing ID.
//   - While menu is open:
//       * Short press increments the current setting (1..8 wrap).
//       * Long press advances to the next menu page (0 -> 1 -> 2 -> 3 -> 0).
//   - Both actions reset the 3-second inactivity auto-save timer.
void handleButton(uint32_t nowMs) {
  switch (button.poll(nowMs)) {
    case wing_hal::ButtonEvent::ShortPress:
      saveFlashActive = false;
      if (buttonLatch) {
        storage.settings[menuIndex]++;
        if (storage.settings[menuIndex] > 8) {
          storage.settings[menuIndex] = 1;
        }
      } else {
        menuIndex = 0;
        buttonLatch = true;
      }
      lastMenuMillis = nowMs;
      menuBlinkStartMs = nowMs;
      break;

    case wing_hal::ButtonEvent::LongPress:
      saveFlashActive = false;
      if (buttonLatch) {
        menuIndex++;
        if (menuIndex >= sizeof(storage.settings)) {
          menuIndex = 0;
        }
      } else {
        menuIndex = 0;
        buttonLatch = true;
      }
      lastMenuMillis = nowMs;
      menuBlinkStartMs = nowMs;
      break;

    case wing_hal::ButtonEvent::None:
      break;
  }
}

// Displays the active menu page's color and value (1..8), adapting automatically
// to how many LEDs the current ModelLayout has:
//   - >= 17 LEDs (e.g. flying wing): spaced LEDs at indices 2, 4, ..., 16
//   - 8..16 LEDs: contiguous LEDs at indices 0..value-1
//   - < 8 LEDs (e.g. 2-3 LED wingtips): blink-count across all LEDs
void renderMenuLeds(uint32_t nowMs) {
  patterns.renderSolid(0, 0, 0);

  const CRGB color = kMenuColors[menuIndex];
  const uint8_t value = storage.settings[menuIndex];
  constexpr uint16_t kTotalLeds = board::kModelLayout.totalLeds;

  if (kTotalLeds >= 17) {
    for (uint8_t x = 1; x <= value; ++x) {
      leds[x * 2] = color;
    }
  } else if (kTotalLeds >= 8) {
    for (uint8_t x = 0; x < value; ++x) {
      leds[x] = color;
    }
  } else if (kTotalLeds > 0) {
    uint32_t activeSpanMs = static_cast<uint32_t>(value) * kMenuBlinkPeriodMs;
    uint32_t cycleMs = activeSpanMs + kMenuBlinkPauseMs;
    uint32_t elapsed = (nowMs - menuBlinkStartMs) % cycleMs;
    if (elapsed < activeSpanMs && (elapsed % kMenuBlinkPeriodMs) < kMenuBlinkOnMs) {
      patterns.renderSolid(color);
    }
  }

  // Show true brightness on Menu 2; enforce a readable floor on Menus 0, 1, and 3.
  uint8_t cfgBri = configuredBrightness();
  uint8_t menuBri = (menuIndex == 2 || cfgBri >= kMenuMinBrightness) ? cfgBri : kMenuMinBrightness;
  FastLED.setBrightness(menuBri);
}

// Runs each animation frame while the menu is open: renders the menu indicator,
// listens for RC stick sweeps on Menu 3 (extending the timeout while moving),
// and auto-saves to EEPROM once idle for 3 seconds.
void menuDisplay(uint32_t nowMs) {
  renderMenuLeds(nowMs);

  if (menuIndex == 3) {
    if (pwmMapper.updateCalibration(pwmInput.readUs())) {
      lastMenuMillis = nowMs;
    }
  }

  if (nowMs - lastMenuMillis > kMenuTimeoutMs) {
    pwmMapper.setSteps(storage.settings[3]);
    pwmMapper.resetCalibration();
    storage.pwmLowVal = pwmMapper.lowUs();
    storage.pwmHighVal = pwmMapper.highUs();
    pwmMapper.copyLutTo(storage.pwmLut);
    buttonLatch = false;
    menuIndex = 0;
    settingsStore.save(storage);

    saveFlashActive = true;
    saveFlashStartMs = nowMs;
  }
}

}  // namespace

// Runs once on power-up (just like setup() in an Arduino .ino sketch).
void setup() {
  delay(3000);  // Power-up sanity delay (protects LEDs / gives BEC time to settle)

  // Start interrupt-driven RC PWM pulse measurement on D2.
  pwmInput.begin(board::kPwmInputPin);

  // Load saved settings from EEPROM (or keep defaults if blank), then build the
  // PWM hysteresis table immediately so it is valid from the very first frame.
  settingsStore.load(storage, kConfigVersion, 3);
  pwmMapper.configure(storage.settings[3], storage.pwmLowVal, storage.pwmHighVal);
  pwmMapper.copyLutTo(storage.pwmLut);

  // Start hardware Serial at 2400 baud, apply HC-12 boot defaults (AT+P5 power,
  // AT+B2400 baud), then return SET HIGH and settle in transparent radio mode.
  BOARD_HC12_SERIAL.begin(hc12::kBaudRate);
  hc12Link.configureBootDefaults();

  // Register left and right LED strips with FastLED using board_config.h pins.
  constexpr uint16_t kHalfLeds = board::kModelLayout.totalLeds / 2;
  FastLED.addLeds<BOARD_LED_CHIPSET, board::kLeftLedDataPin, board::kLeftLedClockPin, BOARD_LED_COLOR_ORDER>(
      leds, 0, kHalfLeds);
  FastLED.addLeds<BOARD_LED_CHIPSET, board::kRightLedDataPin, board::kRightLedClockPin, BOARD_LED_COLOR_ORDER>(
      leds, kHalfLeds, board::kModelLayout.totalLeds - kHalfLeds);
  FastLED.setBrightness(configuredBrightness());
  FastLED.setMaxPowerInVoltsAndMilliamps(board::kMaxPowerVolts, board::kMaxPowerMilliamps);
  set_max_power_indicator_LED(board::kPowerIndicatorLedPin);

  // Configure menu button on D9 with internal pull-up.
  button.begin(board::kButtonPin);
}

// Runs continuously: button & radio are checked as fast as possible on every
// iteration, while LED frames are rendered at a steady 120 FPS.
void loop() {
  handleButton(millis());
  pollHc12();

  EVERY_N_MILLIS(1000 / board::kTargetFps) {
    // Convert latest RC pulse width (us) into a hysteresis-filtered slot (0..steps-1).
    uint8_t select = pwmMapper.update(pwmInput.readUs());
    uint32_t nowMs = millis();
    patterns.tickHue();

    // End the brief white save-confirmation flash and restore configured brightness.
    if (saveFlashActive && (nowMs - saveFlashStartMs >= kSaveFlashMs)) {
      saveFlashActive = false;
      FastLED.setBrightness(configuredBrightness());
    }

    if (buttonLatch) {
      menuDisplay(nowMs);
    } else if (saveFlashActive) {
      patterns.renderSolid(255, 255, 255);
    } else {
      // Operating mode chosen in Menu 1 (Yellow):
      //   1 = HC-12 wireless music-sync (PWM slot 0 overrides with panic nav lights)
      //   2..7 = standalone built-in animations
      //   8 = RC transmitter PWM switch chooses between 8 animations
      switch (storage.settings[1]) {
        case 1:
          if (select < 1) {
            patterns.renderNavLight();  // panic mode
          } else {
            patterns.renderHc12(nowMs);
          }
          break;
        case 2:
          EVERY_N_SECONDS(2) colorStepper.nextRainbow(33, 255);
          patterns.renderSolid(colorStepper.current());
          break;
        case 3:
          EVERY_N_SECONDS(2) colorStepper.nextRandom(255);
          patterns.renderSolid(colorStepper.current());
          break;
        case 4:
          patterns.renderRainbowWithGlitter(4, 100);
          break;
        case 5:
          patterns.renderConfetti(75, 29);
          break;
        case 6:
          patterns.renderSinelon(37, 4);
          break;
        case 7:
          patterns.renderBpm(120, 4);
          break;
        case 8:  // RC PWM mode selector
          switch (select) {
            case 0:
              patterns.renderNavLight();
              break;
            case 1:
              EVERY_N_SECONDS(2) colorStepper.nextRandom(255);
              patterns.renderSolid(colorStepper.current());
              break;
            case 2:
              patterns.renderFire();
              break;
            case 3:
              patterns.renderPride(nowMs);
              break;
            case 4:
              patterns.renderConfetti(75, 29);
              break;
            case 5:
              EVERY_N_SECONDS(2) colorStepper.nextRainbow(33, 255);
              patterns.renderSolid(colorStepper.current());
              break;
            case 6:
              patterns.renderBpm(120, 4);
              break;
            case 7:
              patterns.renderSinelon(37, 4);
              break;
            default:
              patterns.renderNavLight();
              break;
          }
          break;
      }
    }

    // Push the updated `leds[]` frame buffer out to the physical LED strips.
    FastLED.show();
  }
}
