#include <Arduino.h>
#include <FastLED.h>
#include <AceButton.h>

#include "board_config.h"
#include <ColorStepper.h>
#include <Hc12Link.h>
#include <Hc12Protocol.h>
#include <PwmInput.h>
#include <PwmMapper.h>
#include <SettingsStore.h>

using namespace ace_button;

namespace {

constexpr uint8_t kFireCooling = 60;
constexpr uint8_t kFireSparking = 90;
constexpr unsigned long kBlinkTimeMs = 500UL;
constexpr unsigned long kStrobeTimeMs = 1500UL;
constexpr unsigned long kMenuTimeoutMs = 3000UL;
constexpr unsigned long kMenuIncrementWindowMs = 1500UL;

constexpr char kConfigVersion[4] = "ls4";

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

// Hardware & shared modules
wing_hal::PwmInput pwmInput;
wing_hal::SettingsStore settingsStore(board::kEepromConfigStart);
wing_hal::Hc12Link hc12Link(BOARD_HC12_SERIAL, board::kHc12SetPin);
hc12::Parser hc12Parser;
pwm_mapper::PwmMapper pwmMapper;
color_utils::ColorStepper colorStepper;
AceButton button(board::kButtonPin);

// Active and previous wireless packets (for momentary blink/strobe return)
hc12::Packet activePacket = {};
hc12::Packet prevPacket = {};

// Timers & state latches
unsigned long lastMenuMillis = 0;
unsigned long lastBlinkMillis = 0;
unsigned long lastStrobeStartMillis = 0;
bool buttonLatch = false;
bool blinkLatch = false;
bool strobeLatch = false;
uint8_t menuIndex = 0;

// FastLED frame buffer & animation state
CRGB leds[board::kNumLeds];
bool gReverseDirection = false;
uint8_t gHue = 0;

// Strobe flash toggle state
bool isStrobeOn = false;
uint32_t lastStrobeToggleMs = 0;

void fillSolid(uint8_t r, uint8_t g, uint8_t b) {
  fill_solid(leds, board::kNumLeds, CRGB(r, g, b));
}

void fillSolid(const CRGB& color) {
  fill_solid(leds, board::kNumLeds, color);
}

void restorePreviousPattern() {
  if (activePacket.pattern == prevPacket.pattern) {
    activePacket = {0, hc12::kPatternSolid, 200, 0, 0};
  } else {
    activePacket = prevPacket;
  }
}

// Strobes for kStrobeTimeMs then returns to the previous pattern (HC-12 only)
void strobe(uint8_t strobeMs, uint8_t hue, uint8_t sat) {
  if (!strobeLatch) {
    lastStrobeStartMillis = millis();
    strobeLatch = true;
  }
  uint32_t ms = millis();
  if (ms - lastStrobeToggleMs >= strobeMs) {
    fill_solid(leds, board::kNumLeds, isStrobeOn ? CHSV(0, 0, 0) : CHSV(hue, sat, 255));
    isStrobeOn = !isStrobeOn;
    lastStrobeToggleMs = ms;
  }
  if (strobeLatch && millis() - lastStrobeStartMillis > kStrobeTimeMs) {
    strobeLatch = false;
    restorePreviousPattern();
  }
}

// Shows requested colour for kBlinkTimeMs then returns to the previous pattern (HC-12 only)
void blinko(uint8_t r, uint8_t g, uint8_t b) {
  if (!blinkLatch) {
    blinkLatch = true;
    lastBlinkMillis = millis();
    fillSolid(r, g, b);
  } else if (millis() - lastBlinkMillis > kBlinkTimeMs) {
    blinkLatch = false;
    restorePreviousPattern();
  }
}

void Fire2012L() {
  static byte heat[board::kZoneLeds];
  for (uint16_t i = 0; i < board::kZoneLeds; ++i) {
    heat[i] = qsub8(heat[i], random8(0, ((kFireCooling * 10) / board::kZoneLeds) + 2));
  }
  for (int k = board::kZoneLeds - 1; k >= 2; --k) {
    heat[k] = (heat[k - 1] + heat[k - 2] + heat[k - 2]) / 3;
  }
  if (random8() < kFireSparking) {
    uint8_t y = random8(7);
    heat[y] = qadd8(heat[y], random8(160, 255));
  }
  for (uint16_t j = 0; j < board::kZoneLeds; ++j) {
    CRGB color = HeatColor(heat[j]);
    uint16_t pixelnumber = gReverseDirection ? (board::kZoneLeds - 1 - j) : j;
    leds[pixelnumber] = color;
    leds[board::kZoneLeds * 2 - 1 - pixelnumber] = color;
  }
}

void Fire2012R() {
  static byte heat[board::kZoneLeds];
  for (uint16_t i = 0; i < board::kZoneLeds; ++i) {
    heat[i] = qsub8(heat[i], random8(0, ((kFireCooling * 10) / board::kZoneLeds) + 2));
  }
  for (int k = board::kZoneLeds - 1; k >= 2; --k) {
    heat[k] = (heat[k - 1] + heat[k - 2] + heat[k - 2]) / 3;
  }
  if (random8() < kFireSparking) {
    uint8_t y = random8(7);
    heat[y] = qadd8(heat[y], random8(160, 255));
  }
  for (uint16_t j = 0; j < board::kZoneLeds; ++j) {
    CRGB color = HeatColor(heat[j]);
    uint16_t pixelnumber = gReverseDirection ? (board::kZoneLeds - 1 - j) : j;
    leds[board::kZoneLeds * 2 + pixelnumber] = color;
    leds[board::kZoneLeds * 4 - 1 - pixelnumber] = color;
  }
}

void addGlitter(fract8 chanceOfGlitter) {
  if (random8() < chanceOfGlitter) {
    leds[random16(board::kNumLeds)] += CRGB::White;
  }
}

void rainbowWithGlitter_2(uint8_t stripeDensity, uint8_t chanceOfGlitter) {
  fill_rainbow(leds, board::kNumLeds, gHue, stripeDensity);
  addGlitter(chanceOfGlitter);
}

void confetti_2(uint8_t colorVariation, uint8_t fadeAmount) {
  fadeToBlackBy(leds, board::kNumLeds, fadeAmount);
  uint16_t pos = random16(board::kNumLeds);
  leds[pos] += CHSV(gHue + random8(colorVariation), 200, 255);
}

void sinelon_2(uint8_t bpmSpeed, uint8_t fadeAmount) {
  fadeToBlackBy(leds, board::kNumLeds, fadeAmount);
  uint16_t pos = beatsin16(bpmSpeed, 0, board::kNumLeds - 1);
  leds[pos] += CHSV(gHue, 255, 192);
}

void bpm_2(uint8_t bpmSpeed, uint8_t stripeWidth) {
  CRGBPalette16 palette = PartyColors_p;
  uint8_t beat = beatsin8(bpmSpeed, 64, 255);
  for (uint16_t i = 0; i < board::kNumLeds; ++i) {
    leds[i] = ColorFromPalette(palette, gHue + (i * stripeWidth), beat);
  }
}

void juggle_2(uint8_t numDots, uint8_t baseBpmSpeed) {
  fadeToBlackBy(leds, board::kNumLeds, 100);
  uint8_t dothue = 0;
  for (uint8_t i = 0; i < numDots; ++i) {
    leds[beatsin16(i + baseBpmSpeed, 0, board::kNumLeds - 1)] |= CHSV(dothue, 255, 224);
    dothue += (256 / numDots);
  }
}

void pride() {
  static uint16_t sPseudotime = 0;
  static uint16_t sLastMillis = 0;
  static uint16_t sHue16 = 0;

  uint8_t sat8 = beatsin88(87, 220, 250);
  uint8_t brightdepth = beatsin88(341, 96, 224);
  uint16_t brightnessthetainc16 = beatsin88(203, (25 * 256), (40 * 256));
  uint8_t msmultiplier = beatsin88(147, 23, 60);
  uint16_t hue16 = sHue16;
  uint16_t hueinc16 = beatsin88(113, 1, 3000);

  uint16_t ms = millis();
  uint16_t deltams = ms - sLastMillis;
  sLastMillis = ms;
  sPseudotime += deltams * msmultiplier;
  sHue16 += deltams * beatsin88(400, 5, 9);

  uint16_t brightnesstheta16 = sPseudotime;
  for (uint16_t i = 0; i < board::kNumLeds; ++i) {
    hue16 += hueinc16;
    uint8_t hue8 = hue16 / 256;
    brightnesstheta16 += brightnessthetainc16;
    uint16_t b16 = sin16(brightnesstheta16) + 32768;
    uint16_t bri16 = (uint32_t)((uint32_t)b16 * (uint32_t)b16) / 65536;
    uint8_t bri8 = (uint32_t)(((uint32_t)bri16) * brightdepth) / 65536;
    bri8 += (255 - brightdepth);
    CRGB newcolor = CHSV(hue8, sat8, bri8);
    uint16_t pixelnumber = (board::kNumLeds - 1) - i;
    nblend(leds[pixelnumber], newcolor, 64);
  }
}

// White centre with red left and green right wingtips (panic / nav mode)
void navLight() {
  fillSolid(255, 255, 255);
  fill_solid(&leds[board::kNumLeds / 4 - board::kNavLightWidth], board::kNavLightWidth * 2, CRGB(255, 0, 0));
  fill_solid(&leds[board::kNumLeds / 4 * 3 - board::kNavLightWidth], board::kNavLightWidth * 2, CRGB(0, 255, 0));
}

void renderHc12Pattern() {
  switch (activePacket.pattern) {
    case hc12::kPatternSolid:
      fillSolid(activePacket.param0, activePacket.param1, activePacket.param2);
      break;
    case hc12::kPatternFire:
      Fire2012L();
      Fire2012R();
      break;
    case hc12::kPatternPride:
      pride();
      break;
    case hc12::kPatternBlink:
      blinko(activePacket.param0, activePacket.param1, activePacket.param2);
      break;
    case hc12::kPatternRainbowGlitter:
      rainbowWithGlitter_2(activePacket.param0, activePacket.param1);
      break;
    case hc12::kPatternSinelon:
      sinelon_2(activePacket.param0, activePacket.param1);
      break;
    case hc12::kPatternBpm:
      bpm_2(activePacket.param0, activePacket.param1);
      break;
    case hc12::kPatternConfetti:
      confetti_2(activePacket.param0, activePacket.param1);
      break;
    case hc12::kPatternJuggle:
      juggle_2(activePacket.param0, activePacket.param1);
      break;
    case hc12::kPatternStrobe:
      strobe(activePacket.param0, activePacket.param1, activePacket.param2);
      break;
    default:
      fillSolid(255, 255, 255);
      break;
  }
}

void pollHc12() {
  while (hc12Link.available() > 0) {
    hc12::Packet incoming;
    if (hc12Parser.feed(static_cast<uint8_t>(hc12Link.read()), incoming)) {
      if (hc12::matchesAddress(incoming.address, storage.settings[0])) {
        prevPacket = activePacket;
        activePacket = incoming;
      }
    }
  }
}

void menuDisplay() {
  fillSolid(0, 0, 0);
  for (uint8_t x = 1; x <= storage.settings[menuIndex]; ++x) {
    leds[x * 2] = CHSV(menuIndex * (256 / sizeof(storage.settings)), 255, 255);
    FastLED.setBrightness(storage.settings[2] * 32 - 1);
  }
  if (menuIndex == 3) {
    pwmMapper.updateCalibration(pwmInput.readUs());
  }
  if (millis() - lastMenuMillis > kMenuTimeoutMs) {
    pwmMapper.setSteps(storage.settings[3]);
    pwmMapper.resetCalibration();
    storage.pwmLowVal = pwmMapper.lowUs();
    storage.pwmHighVal = pwmMapper.highUs();
    pwmMapper.copyLutTo(storage.pwmLut);
    buttonLatch = false;
    settingsStore.save(storage);
  }
}

void handleEvent(AceButton* /*button*/, uint8_t eventType, uint8_t /*buttonState*/) {
  switch (eventType) {
    case AceButton::kEventReleased:
      if (millis() - lastMenuMillis < kMenuIncrementWindowMs) {
        storage.settings[menuIndex]++;
        if (storage.settings[menuIndex] > 8) {
          storage.settings[menuIndex] = 1;
        }
      }
      buttonLatch = true;
      lastMenuMillis = millis();
      break;
    case AceButton::kEventLongPressed:
      buttonLatch = true;
      menuIndex++;
      if (menuIndex > sizeof(storage.settings) - 1) {
        menuIndex = 0;
      }
      lastMenuMillis = millis();
      break;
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

  /*
    PIXEL REFERENCE
         0        83
        /          \
       / /41    42\ \
      / /          \ \
    20/ /            \ \63
       / 21        62 \
  */
  FastLED.addLeds<BOARD_LED_CHIPSET, board::kLeftLedDataPin, board::kLeftLedClockPin, BOARD_LED_COLOR_ORDER>(
      leds, 0, board::kNumLeds / 2);
  FastLED.addLeds<BOARD_LED_CHIPSET, board::kRightLedDataPin, board::kRightLedClockPin, BOARD_LED_COLOR_ORDER>(
      leds, board::kNumLeds / 2, board::kNumLeds / 2);
  FastLED.setBrightness(storage.settings[2] * 32 - 1);
  FastLED.setMaxPowerInVoltsAndMilliamps(board::kMaxPowerVolts, board::kMaxPowerMilliamps);
  set_max_power_indicator_LED(board::kPowerIndicatorLedPin);

  pinMode(board::kButtonPin, INPUT_PULLUP);
  ButtonConfig* buttonConfig = button.getButtonConfig();
  buttonConfig->setEventHandler(handleEvent);
  buttonConfig->setFeature(ButtonConfig::kFeatureLongPress);
  buttonConfig->setFeature(ButtonConfig::kFeatureSuppressAfterLongPress);
}

void loop() {
  button.check();
  pollHc12();

  EVERY_N_MILLIS(1000 / board::kTargetFps) {
    uint8_t select = pwmMapper.update(pwmInput.readUs());
    gHue++;  // slowly cycle the base color through the rainbow

    if (buttonLatch) {
      menuDisplay();
    } else {
      switch (storage.settings[1]) {
        case 1:
          if (select < 1) {
            navLight();  // panic mode
          } else {
            renderHc12Pattern();
          }
          break;
        case 2:
          EVERY_N_SECONDS(2) colorStepper.nextRainbow(33, 255);
          fillSolid(colorStepper.current());
          break;
        case 3:
          EVERY_N_SECONDS(2) colorStepper.nextRandom(255);
          fillSolid(colorStepper.current());
          break;
        case 4:
          rainbowWithGlitter_2(4, 100);
          break;
        case 5:
          confetti_2(75, 29);
          break;
        case 6:
          sinelon_2(37, 4);
          break;
        case 7:
          bpm_2(120, 4);
          break;
        case 8:  // RC PWM mode selector
          switch (select) {
            case 0:
              navLight();
              break;
            case 1:
              EVERY_N_SECONDS(2) colorStepper.nextRandom(255);
              fillSolid(colorStepper.current());
              break;
            case 2:
              Fire2012L();
              Fire2012R();
              break;
            case 3:
              pride();
              break;
            case 4:
              confetti_2(75, 29);
              break;
            case 5:
              EVERY_N_SECONDS(2) colorStepper.nextRainbow(33, 255);
              fillSolid(colorStepper.current());
              break;
            case 6:
              bpm_2(120, 4);
              break;
            case 7:
              sinelon_2(37, 4);
              break;
            default:
              navLight();
              break;
          }
          break;
      }
    }

    FastLED.show();
  }
}
