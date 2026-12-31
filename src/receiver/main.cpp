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

namespace {

constexpr uint32_t kMenuTimeoutMs = 3000UL;
constexpr uint32_t kSaveFlashMs = 100UL;
constexpr uint32_t kMenuBlinkOnMs = 150UL;
constexpr uint32_t kMenuBlinkPeriodMs = 300UL;  // 150 ms on + 150 ms off
constexpr uint32_t kMenuBlinkPauseMs = 600UL;
constexpr uint8_t kMenuMinBrightness = 128;

constexpr uint16_t kButtonDebounceMs = 50;
constexpr uint16_t kButtonLongPressMs = 850;

constexpr char kConfigVersion[4] = "ls4";

const CRGB kMenuColors[4] = {
  CRGB::Red,     // Menu 0: Wing ID (1-8)
  CRGB::Yellow,  // Menu 1: Operating mode (1-8)
  CRGB::Blue,    // Menu 2: Brightness (1-8)
  CRGB::Purple,  // Menu 3: PWM divisions (1-8) & stick calibration
};

// EEPROM settings layout (preserved for compatibility with existing flashed boards):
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

StoreStruct storage = {
  {'l', 's', '4', '\0'},
  {1, 1, 8, 3},
  pwm_mapper::kDefaultCenterUs,
  pwm_mapper::kDefaultCenterUs,
  {}
};

// Frame buffer & pattern engine
CRGB leds[board::kModelLayout.totalLeds];
led_patterns::PatternEngine patterns(leds, board::kModelLayout);

// Hardware & shared modules
wing_hal::PwmInput pwmInput;
wing_hal::SettingsStore settingsStore(board::kEepromConfigStart);
wing_hal::Hc12Link hc12Link(BOARD_HC12_SERIAL, board::kHc12SetPin);
wing_hal::Button button(kButtonDebounceMs, kButtonLongPressMs);
hc12::Parser hc12Parser;
pwm_mapper::PwmMapper pwmMapper;
color_utils::ColorStepper colorStepper;

// Menu & save-confirmation state
uint32_t lastMenuMillis = 0;
uint32_t menuBlinkStartMs = 0;
uint32_t saveFlashStartMs = 0;
bool buttonLatch = false;
bool saveFlashActive = false;
uint8_t menuIndex = 0;

uint8_t configuredBrightness() {
  return static_cast<uint8_t>(storage.settings[2] * 32 - 1);
}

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

void setup() {
  delay(3000);  // sanity delay

  pwmInput.begin(board::kPwmInputPin);

  // Load config from EEPROM and initialize PWM mapper LUT
  settingsStore.load(storage, kConfigVersion, 3);
  pwmMapper.configure(storage.settings[3], storage.pwmLowVal, storage.pwmHighVal);
  pwmMapper.copyLutTo(storage.pwmLut);

  // Configure HC-12 link in transparent mode at 2400 baud
  hc12Link.beginTransparent(80);
  BOARD_HC12_SERIAL.begin(hc12::kBaudRate);

  constexpr uint16_t kHalfLeds = board::kModelLayout.totalLeds / 2;
  FastLED.addLeds<BOARD_LED_CHIPSET, board::kLeftLedDataPin, board::kLeftLedClockPin, BOARD_LED_COLOR_ORDER>(
      leds, 0, kHalfLeds);
  FastLED.addLeds<BOARD_LED_CHIPSET, board::kRightLedDataPin, board::kRightLedClockPin, BOARD_LED_COLOR_ORDER>(
      leds, kHalfLeds, board::kModelLayout.totalLeds - kHalfLeds);
  FastLED.setBrightness(configuredBrightness());
  FastLED.setMaxPowerInVoltsAndMilliamps(board::kMaxPowerVolts, board::kMaxPowerMilliamps);
  set_max_power_indicator_LED(board::kPowerIndicatorLedPin);

  button.begin(board::kButtonPin);
}

void loop() {
  handleButton(millis());
  pollHc12();

  EVERY_N_MILLIS(1000 / board::kTargetFps) {
    uint8_t select = pwmMapper.update(pwmInput.readUs());
    uint32_t nowMs = millis();
    patterns.tickHue();

    if (saveFlashActive && (nowMs - saveFlashStartMs >= kSaveFlashMs)) {
      saveFlashActive = false;
      FastLED.setBrightness(configuredBrightness());
    }

    if (buttonLatch) {
      menuDisplay(nowMs);
    } else if (saveFlashActive) {
      patterns.renderSolid(255, 255, 255);
    } else {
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

    FastLED.show();
  }
}
