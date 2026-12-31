// =============================================================================
// Aircraft Receiver Entrypoint (src/receiver/main.cpp)
// =============================================================================
// Think of this file as the `.ino` sketch for the Arduino Nano / LGT8F328P on
// the aircraft. Instead of putting all pin numbers, radio parsing, PWM math,
// EEPROM code, and LED animations in one huge file, this file wires together
// our reusable modules:
//
//   - include/board_config.h -> selects pinout & LED layout (nano_rev2.h)
//   - lib/WingHal/           -> Button, PwmInput (ISR), SettingsStore, Hc12Link
//   - lib/Hc12Protocol/      -> 10-byte HC-12 wireless frame parser & addressing
//   - lib/PwmMapper/         -> RC stick calibration & hysteresis switch selector
//   - lib/ColorUtils/        -> ColorStepper for rainbow/random color stepping
//   - lib/LedPatterns/       -> 2-layer PatternEngine (Base + Overlay + local
//                               minFloor / tipAnchor) & ModelLayout zones
//
// See ARCHITECTURE.md and REDESIGN_PLAN.md in the project root for details.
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
constexpr uint8_t kMenuPageCount = 6;         // 0..5 (ID, Mode, Bri, PWM, Anchor, Floor)

constexpr uint16_t kButtonDebounceMs = 50;    // Software debounce for tact switch
constexpr uint16_t kButtonLongPressMs = 850;  // Hold time to advance menu page

// Version tag stored at the start of EEPROM ("ls5" drops the redundant 27-byte
// pwmLut and adds local pilot accessibility settings tipAnchor + minFloor).
constexpr char kConfigVersion[4] = "ls5";

// Explicit RGB colour for each of the 6 menu pages (easy to tell apart outdoors).
const CRGB kMenuColors[kMenuPageCount] = {
  CRGB::Red,     // Menu 0: Wing ID (1-8)
  CRGB::Yellow,  // Menu 1: Operating mode (1-8)
  CRGB::Blue,    // Menu 2: Brightness (1-8)
  CRGB::Purple,  // Menu 3: PWM divisions (1-8) & stick calibration
  CRGB::Aqua,    // Menu 4: Tip Anchor (1=Off, 2=Nav Red/Green, 3=White)
  CRGB::Green,   // Menu 5: Night Floor (1=0%, 2=5%, ..., 8=35%)
};

// Shrunken 14-byte EEPROM settings layout ("ls5"):
//   settings[0]: wing ID 1-8                                  (Red)
//   settings[1]: mode (1=wireless, 2-7=standalone, 8=RC PWM)  (Yellow)
//   settings[2]: brightness 1-8                               (Blue)
//   settings[3]: PWM divisions 1-8                            (Purple)
//   tipAnchor:   0=Off, 1=Nav (Red/Green), 2=White            (Aqua, shown as 1-3 LEDs)
//   minFloor:    0..35% night visibility floor (default 0%)   (Green, shown as 1-8 LEDs)
struct StoreStruct {
  char version[4];
  uint8_t settings[4];
  uint16_t pwmLowVal;
  uint16_t pwmHighVal;
  uint8_t tipAnchor;
  uint8_t minFloor;
};

// Safe defaults used when EEPROM does not yet contain "ls5".
// minFloor defaults to 0 so fading patterns like Confetti fade cleanly to black.
StoreStruct storage = {
  {'l', 's', '5', '\0'},
  {1, 1, 8, 3},
  pwm_mapper::kDefaultCenterUs,
  pwm_mapper::kDefaultCenterUs,
  0,  // tipAnchor: Off
  0,  // minFloor: 0%
};

// Global LED pixel buffer sized automatically from the active board's ModelLayout,
// plus the 2-layer PatternEngine that draws every animation into `leds[]`.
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
bool buttonLatch = false;      // True while the colour config menu is open
bool saveFlashActive = false;  // True during the brief white "saved" flash
uint8_t menuIndex = 0;         // Active menu page (0..5)

// Maps stored brightness setting (1..8) to FastLED's 0..255 brightness range (31..255).
uint8_t configuredBrightness() {
  return static_cast<uint8_t>(storage.settings[2] * 32 - 1);
}

// Applies local pilot accessibility settings from `storage` into PatternEngine.
void applyLocalAccessibility() {
  uint8_t anchor = (storage.tipAnchor <= 2) ? storage.tipAnchor : 0;
  patterns.setTipAnchor(static_cast<led_patterns::TipAnchorMode>(anchor));
  patterns.setMinFloorPercent(storage.minFloor);
}

// Returns the 1..8 LED count representing the current value of `page`.
uint8_t menuDisplayValue(uint8_t page) {
  if (page < 4) {
    return storage.settings[page];
  }
  if (page == 4) {
    // tipAnchor (0..2) displays as 1..3 LEDs so the menu is never completely dark.
    return static_cast<uint8_t>((storage.tipAnchor % 3) + 1);
  }
  // minFloor (0..35% in 5% steps) displays as 1..8 LEDs (1 = 0%, 8 = 35%).
  return static_cast<uint8_t>((storage.minFloor / 5) + 1);
}

// Advances the setting on `page` by one step (wrapping around cleanly).
void incrementMenuSetting(uint8_t page) {
  if (page < 4) {
    storage.settings[page]++;
    if (storage.settings[page] > 8) {
      storage.settings[page] = 1;
    }
  } else if (page == 4) {
    storage.tipAnchor = static_cast<uint8_t>((storage.tipAnchor + 1) % 3);
    applyLocalAccessibility();
  } else if (page == 5) {
    storage.minFloor = static_cast<uint8_t>(storage.minFloor + 5);
    if (storage.minFloor > led_patterns::kMaxMinFloorPercent) {
      storage.minFloor = 0;
    }
    applyLocalAccessibility();
  }
}

// Drains any waiting bytes from the HC-12 serial port into the packet parser.
// Valid packets targeting this wing (ID, All=0, Even=10, Odd=11) update either
// the Base Layer or the timed Overlay Layer inside PatternEngine.
void pollHc12(uint32_t nowMs) {
  while (hc12Link.available() > 0) {
    hc12::Packet incoming;
    if (hc12Parser.feed(static_cast<uint8_t>(hc12Link.read()), incoming)) {
      if (hc12::matchesAddress(incoming.address, storage.settings[0])) {
        patterns.applyHc12Packet(incoming, nowMs);
      }
    }
  }
}

// 1-button menu state machine:
//   - From idle (menu closed): either short or long press opens Menu 0 (Red)
//     without changing any setting, so you can safely inspect your Wing ID.
//   - While menu is open:
//       * Short press increments the current setting.
//       * Long press advances to the next menu page (0 -> 1 -> 2 -> 3 -> 4 -> 5 -> 0).
//   - Both actions reset the 3-second inactivity auto-save timer.
void handleButton(uint32_t nowMs) {
  switch (button.poll(nowMs)) {
    case wing_hal::ButtonEvent::ShortPress:
      saveFlashActive = false;
      if (buttonLatch) {
        incrementMenuSetting(menuIndex);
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
        if (menuIndex >= kMenuPageCount) {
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

// Displays the active menu page's colour and value (1..8), adapting automatically
// to how many LEDs the current ModelLayout has:
//   - >= 17 LEDs (e.g. flying wing): spaced LEDs at indices 2, 4, ..., 16
//   - 8..16 LEDs: contiguous LEDs at indices 0..value-1
//   - < 8 LEDs (e.g. 2-3 LED wingtips): blink-count across all LEDs
void renderMenuLeds(uint32_t nowMs) {
  patterns.fillSolid(0, 0, 0);

  const CRGB color = kMenuColors[menuIndex];
  const uint8_t value = menuDisplayValue(menuIndex);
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
      patterns.fillSolid(color);
    }
  }

  // Show true brightness on Menu 2; enforce a readable floor on all other pages.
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
    applyLocalAccessibility();
    if (storage.settings[1] != 1) {
      patterns.clearOverlay();
    }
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

  // Load saved "ls5" settings from EEPROM (or keep defaults if blank), rebuild
  // the PWM hysteresis LUT in RAM, and apply local tipAnchor / minFloor options.
  settingsStore.load(storage, kConfigVersion, 3);
  pwmMapper.configure(storage.settings[3], storage.pwmLowVal, storage.pwmHighVal);
  applyLocalAccessibility();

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
  uint32_t loopMs = millis();
  handleButton(loopMs);
  if (storage.settings[1] == 1) {
    pollHc12(loopMs);
  }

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
      patterns.fillSolid(255, 255, 255);
    } else {
      // Operating mode chosen in Menu 1 (Yellow):
      //   1 = HC-12 wireless music-sync (PWM slot 0 overrides with steady panic Nav)
      //   2..7 = standalone air-proven animations
      //   8 = RC transmitter PWM switch chooses between 8 air-proven animations
      // All non-panic modes render via patterns.renderFrame(nowMs), which applies
      // Base -> minFloor -> tipAnchor -> timed Overlay right before FastLED.show().
      switch (storage.settings[1]) {
        case 1:
          if (select < 1) {
            patterns.renderNavLight();  // panic orientation override
          } else {
            patterns.renderFrame(nowMs);
          }
          break;
        case 2: {
          EVERY_N_SECONDS(2) colorStepper.nextRainbow(33, 255);
          const CRGB& c = colorStepper.current();
          patterns.setBase(led_patterns::BaseEffect::Solid, c.r, c.g, c.b);
          patterns.renderFrame(nowMs);
          break;
        }
        case 3: {
          EVERY_N_SECONDS(2) colorStepper.nextRandom(255);
          const CRGB& c = colorStepper.current();
          patterns.setBase(led_patterns::BaseEffect::Solid, c.r, c.g, c.b);
          patterns.renderFrame(nowMs);
          break;
        }
        case 4:
          patterns.setBase(led_patterns::BaseEffect::Twinkle, 0, 96, 2);
          patterns.renderFrame(nowMs);
          break;
        case 5:
          patterns.setBase(led_patterns::BaseEffect::Confetti, 75, 29, 0);
          patterns.renderFrame(nowMs);
          break;
        case 6:
          patterns.setBase(led_patterns::BaseEffect::WideSweep, 37, 25, 7);
          patterns.renderFrame(nowMs);
          break;
        case 7:
          patterns.setBase(led_patterns::BaseEffect::BpmWaves, 120, 4, 0);
          patterns.renderFrame(nowMs);
          break;
        case 8:  // RC PWM mode selector (air-proven preset slots 0..7)
          switch (select) {
            case 0:
              patterns.setBase(led_patterns::BaseEffect::NavLight);
              break;
            case 1:
              patterns.setBase(led_patterns::BaseEffect::Pulse, 0, 0, 0);
              break;
            case 2:
              patterns.setBase(led_patterns::BaseEffect::Fire,
                               static_cast<uint8_t>(led_patterns::FirePalette::Classic));
              break;
            case 3:
              patterns.setBase(led_patterns::BaseEffect::TwoToneSplit, 0, 0, 0);
              break;
            case 4:
              patterns.setBase(led_patterns::BaseEffect::Confetti, 75, 29, 0);
              break;
            case 5:
              patterns.setBase(led_patterns::BaseEffect::Twinkle, 0, 96, 2);
              break;
            case 6:
              patterns.setBase(led_patterns::BaseEffect::BpmWaves, 120, 4, 0);
              break;
            case 7:
              patterns.setBase(led_patterns::BaseEffect::WideSweep, 37, 25, 7);
              break;
            default:
              patterns.setBase(led_patterns::BaseEffect::NavLight);
              break;
          }
          patterns.renderFrame(nowMs);
          break;
      }
    }

    // Push the updated `leds[]` frame buffer out to the physical LED strips.
    FastLED.show();
  }
}
