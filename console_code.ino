#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

struct PixelSpan {
  uint8_t y;
  uint8_t x;
  uint8_t length;
};

#include "splash_frames.h"
#include "camera_icon.h"

// Wiring reported for the Raspberry Pi Pico W and 1.54-inch ST7789 display:
// Display BLK -> GP16, CS -> GP17, DC -> GP15, RES -> GP27,
// SDA/MOSI -> GP19, SCL/SCK -> GP18.
// Buttons connect GP13, GP14, and GP12 to GND when pressed.
constexpr int TFT_BLK = 16;
constexpr int TFT_CS = 17;
constexpr int TFT_DC = 15;
constexpr int TFT_RST = 27;
constexpr int TFT_SCK = 18;
constexpr int TFT_MOSI = 19;
constexpr int BUTTON_1 = 13;
constexpr int BUTTON_2 = 14;
constexpr int BUTTON_3 = 12;

Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);

constexpr uint16_t SPLASH_RED = 0xE041;
constexpr uint16_t APP_PURPLE = 0x2006;
constexpr uint16_t CAMERA_CREAM = 0xFFBC;
constexpr uint8_t PHOTO_COUNT = 5;

// Replace this label with your preferred public name.
constexpr const char *DISPLAY_NAME = "[add name]";

enum ButtonPress : uint8_t {
  BUTTON_NONE,
  BUTTON_LEFT,
  BUTTON_RIGHT,
  BUTTON_CENTER
};

uint16_t dim565(uint16_t color, uint8_t level) {
  uint8_t red = (color >> 11) & 0x1F;
  uint8_t green = (color >> 5) & 0x3F;
  uint8_t blue = color & 0x1F;
  red = (red * level) / 20;
  green = (green * level) / 20;
  blue = (blue * level) / 20;
  return (red << 11) | (green << 5) | blue;
}

void drawSplashFrame(const PixelSpan *spans, uint16_t count, uint8_t brightness) {
  // Clear to true black before drawing each frame, so old dots cannot leave trails.
  tft.fillScreen(ST77XX_BLACK);
  uint16_t logoColor = dim565(SPLASH_RED, brightness);
  for (uint16_t i = 0; i < count; i++) {
    PixelSpan span;
    memcpy_P(&span, &spans[i], sizeof(PixelSpan));
    tft.drawFastHLine(span.x, span.y, span.length, logoColor);
  }
}

void fadeSplashOut(const PixelSpan *spans, uint16_t count) {
  // The background is already black; gradually fade the red logo to black.
  for (int8_t step = 19; step >= 0; step--) {
    drawSplashFrame(spans, count, step);
    delay(45);
  }
}

ButtonPress pollButtonPress() {
  ButtonPress pressed = BUTTON_NONE;
  if (digitalRead(BUTTON_3) == LOW) pressed = BUTTON_CENTER;
  else if (digitalRead(BUTTON_1) == LOW) pressed = BUTTON_LEFT;
  else if (digitalRead(BUTTON_2) == LOW) pressed = BUTTON_RIGHT;
  if (pressed == BUTTON_NONE) return BUTTON_NONE;

  delay(25); // debounce
  if (pressed == BUTTON_CENTER && digitalRead(BUTTON_3) != LOW) return BUTTON_NONE;
  if (pressed == BUTTON_LEFT && digitalRead(BUTTON_1) != LOW) return BUTTON_NONE;
  if (pressed == BUTTON_RIGHT && digitalRead(BUTTON_2) != LOW) return BUTTON_NONE;
  while (digitalRead(BUTTON_1) == LOW || digitalRead(BUTTON_2) == LOW ||
         digitalRead(BUTTON_3) == LOW) {
    delay(5);
  }
  return pressed;
}

ButtonPress waitForButtonPress() {
  while (true) {
    ButtonPress pressed = pollButtonPress();
    if (pressed != BUTTON_NONE) return pressed;
    delay(5);
  }
}

void playSplash() {
  // Keep to the four supplied frames: no dots, left, left+middle, all three.
  const PixelSpan *frames[] = {
    splashFrame0, splashFrame1, splashFrame2, splashFrame3
  };
  const uint16_t counts[] = {
    splashFrame0Count, splashFrame1Count, splashFrame2Count, splashFrame3Count
  };
  uint8_t frame = 0;
  while (true) {
    drawSplashFrame(frames[frame], counts[frame], 20);
    uint32_t frameStarted = millis();
    while (millis() - frameStarted < 260) {
      if (pollButtonPress() != BUTTON_NONE) {
        fadeSplashOut(frames[frame], counts[frame]);
        return;
      }
      delay(5);
    }
    frame = (frame + 1) % 4;
  }
}

void showCameraCover() {
  // Simple black home screen with a large rounded camera app tile.
  tft.fillScreen(ST77XX_BLACK);
  tft.setTextWrap(false);
  tft.setTextSize(2);
  tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  tft.setCursor(8, 8);
  tft.print("HOME");
  tft.fillRoundRect(34, 40, 172, 172, 26, APP_PURPLE);
  for (uint16_t i = 0; i < cameraIconCount; i++) {
    PixelSpan span;
    memcpy_P(&span, &cameraIcon[i], sizeof(PixelSpan));
    tft.drawFastHLine(span.x, span.y + 8, span.length, CAMERA_CREAM);
  }
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  tft.setCursor(102, 222);
  tft.print("PHOTOS");
}

// No personal photos are included. Each slot shows a placeholder.
void showPhoto(uint8_t index) {
  tft.fillScreen(ST77XX_BLACK);
  tft.fillRoundRect(16, 48, 208, 144, 16, APP_PURPLE);
  tft.setTextWrap(false);
  tft.setTextSize(2);
  tft.setTextColor(CAMERA_CREAM, APP_PURPLE);
  tft.setCursor(42, 112);
  tft.print("[insert photo]");
  tft.fillRect(0, 0, 32, 17, APP_PURPLE);
  tft.setTextSize(1);
  tft.setCursor(4, 5);
  tft.print(index + 1); tft.print("/"); tft.print(PHOTO_COUNT);
  tft.fillRect(0, 228, 240, 12, APP_PURPLE);
  tft.fillTriangle(8, 234, 15, 230, 15, 238, CAMERA_CREAM);
  tft.fillTriangle(232, 234, 225, 230, 225, 238, CAMERA_CREAM);
  tft.setCursor(84, 230); tft.print("CENTER: HOME");
}

// The pet screen contains a text placeholder for custom artwork.
void showPetPlaceholder() {
  tft.fillScreen(ST77XX_BLACK);
  tft.setTextWrap(false);
  tft.setTextSize(2);
  tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  tft.setCursor(8, 8); tft.print(DISPLAY_NAME);
  tft.fillRoundRect(8, 43, 224, 132, 12, APP_PURPLE);
  tft.setTextColor(CAMERA_CREAM, APP_PURPLE);
  tft.setTextSize(2);
  tft.setCursor(36, 100); tft.print("[insert avatar]");
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  tft.setCursor(81, 228); tft.print("CENTER: HOME");
}

void runHomeScreen() {
  int selected = 0;
  while (true) {
    if (selected == 0) {
      showCameraCover();
      tft.setTextSize(1);
      tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
      tft.setCursor(168, 12); tft.print(DISPLAY_NAME);
    } else {
      tft.fillScreen(ST77XX_BLACK);
      tft.setTextWrap(false);
      tft.setTextSize(2);
      tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
      tft.setCursor(8, 8); tft.print("HOME");
      tft.setTextSize(1);
      tft.setCursor(168, 12); tft.print(DISPLAY_NAME);
      tft.fillRoundRect(34, 40, 172, 172, 26, APP_PURPLE);
      tft.setTextColor(CAMERA_CREAM, APP_PURPLE);
      tft.setTextSize(2);
      tft.setCursor(36, 112); tft.print("[insert avatar]");
      tft.setTextSize(1);
      tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
      tft.setCursor(111, 222); tft.print("PET");
    }
    ButtonPress pressed = waitForButtonPress();
    if (pressed == BUTTON_LEFT || pressed == BUTTON_RIGHT) {
      selected = 1 - selected;
    } else if (pressed == BUTTON_CENTER) {
      if (selected == 0) {
        uint8_t index = 0;
        showPhoto(index);
        while (true) {
          ButtonPress key = waitForButtonPress();
          if (key == BUTTON_CENTER) break;
          if (key == BUTTON_LEFT) index = (index + PHOTO_COUNT - 1) % PHOTO_COUNT;
          if (key == BUTTON_RIGHT) index = (index + 1) % PHOTO_COUNT;
          showPhoto(index);
        }
      } else {
        showPetPlaceholder();
        while (waitForButtonPress() != BUTTON_CENTER) {}
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_1, INPUT_PULLUP);
  pinMode(BUTTON_2, INPUT_PULLUP);
  pinMode(BUTTON_3, INPUT_PULLUP);

  // The display's BLK pin controls its backlight. Turn it on for this test.
  pinMode(TFT_BLK, OUTPUT);
  digitalWrite(TFT_BLK, HIGH);

  SPI.setSCK(TFT_SCK);
  SPI.setTX(TFT_MOSI);
  SPI.begin();

  tft.init(240, 240);
  tft.setRotation(0);
  playSplash();
  runHomeScreen();
}

void loop() {
  // The launcher runs from setup().
}
