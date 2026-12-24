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
#include "memory_art.h"
#include "pet_public_art.h"
#include "snake_art.h"
#include "buttons.h"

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

// One reusable frame buffer keeps screen clears off the physical display.
GFXcanvas16 frameBuffer(240, 240);
Adafruit_GFX &ui = frameBuffer.getBuffer()
  ? static_cast<Adafruit_GFX &>(frameBuffer) : static_cast<Adafruit_GFX &>(tft);

void presentFrame() {
  if (!frameBuffer.getBuffer()) return;
  tft.startWrite();
  tft.setAddrWindow(0, 0, 240, 240);
  tft.writePixels(frameBuffer.getBuffer(), 240UL * 240);
  tft.endWrite();
}

constexpr uint16_t SPLASH_RED = 0xE041;
constexpr uint16_t APP_PURPLE = 0x2006;
constexpr uint16_t CAMERA_CREAM = 0xFFBC;
constexpr uint8_t PHOTO_COUNT = 5;

constexpr const char *DISPLAY_NAME = "[add name]";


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

bool ignoreCenterUntilRelease = false;

ButtonPress pollButtonPress() {
  if (ignoreCenterUntilRelease && digitalRead(BUTTON_3) != LOW)
    ignoreCenterUntilRelease = false;
  ButtonPress pressed = BUTTON_NONE;
  if (!ignoreCenterUntilRelease && digitalRead(BUTTON_3) == LOW) pressed = BUTTON_CENTER;
  else if (digitalRead(BUTTON_1) == LOW) pressed = BUTTON_LEFT;
  else if (digitalRead(BUTTON_2) == LOW) pressed = BUTTON_RIGHT;
  if (pressed == BUTTON_NONE) return BUTTON_NONE;

  delay(25); // debounce
  if (pressed == BUTTON_CENTER && digitalRead(BUTTON_3) != LOW) return BUTTON_NONE;
  if (pressed == BUTTON_LEFT && digitalRead(BUTTON_1) != LOW) return BUTTON_NONE;
  if (pressed == BUTTON_RIGHT && digitalRead(BUTTON_2) != LOW) return BUTTON_NONE;
  while (digitalRead(BUTTON_1) == LOW || digitalRead(BUTTON_2) == LOW ||
         (!ignoreCenterUntilRelease && digitalRead(BUTTON_3) == LOW)) {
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

// Draw nearest-neighbor pixel art directly to the display, without a framebuffer.
void drawArt(const uint16_t *art, int size, int x, int y, int side, bool transparent = false, uint8_t brightness = 20) {
  for (int sy = 0; sy < size; ++sy) {
    int dy = y + sy * side / size;
    int dh = y + (sy + 1) * side / size - dy;
    int sx = 0;
    while (sx < size) {
      uint16_t color = pgm_read_word(art + sy * size + sx);
      int end = sx + 1;
      while (end < size && pgm_read_word(art + sy * size + end) == color) ++end;
      int dx = x + sx * side / size;
      int dw = x + end * side / size - dx;
      if ((!transparent || color != 1) && dw > 0 && dh > 0)
        ui.fillRect(dx, dy, dw, dh, dim565(color, brightness));
      sx = end;
    }
  }
}

void drawCameraMark(int x, int y, int side) {
  // The original camera artwork is stored as horizontal spans.
  // Its source bounds are computed once from the spans.
  int minX = 240, minY = 240, maxX = 0, maxY = 0;
  for (uint16_t i = 0; i < cameraIconCount; ++i) {
    PixelSpan p;
    memcpy_P(&p, &cameraIcon[i], sizeof(p));
    if (p.x < minX) minX = p.x;
    if (p.y < minY) minY = p.y;
    if (p.x + p.length > maxX) maxX = p.x + p.length;
    if (p.y + 1 > maxY) maxY = p.y + 1;
  }
  int width = maxX - minX, height = maxY - minY;
  int scaleBase = width > height ? width : height;
  if (!scaleBase) return;
  int ox = x + (side - width * side / scaleBase) / 2;
  int oy = y + (side - height * side / scaleBase) / 2;
  for (uint16_t i = 0; i < cameraIconCount; ++i) {
    PixelSpan p;
    memcpy_P(&p, &cameraIcon[i], sizeof(p));
    int x0 = ox + (p.x - minX) * side / scaleBase;
    int x1 = ox + (p.x + p.length - minX) * side / scaleBase;
    int y0 = oy + (p.y - minY) * side / scaleBase;
    int y1 = oy + (p.y + 1 - minY) * side / scaleBase;
    if (x1 > x0 && y1 > y0) ui.fillRect(x0, y0, x1-x0, y1-y0, CAMERA_CREAM);
  }
}

void drawLayer(const uint16_t *art, int width, int height, int x, int y, int scale) {
  for (int sy = 0; sy < height; ++sy)
    for (int sx = 0; sx < width; ++sx) {
      uint16_t color = pgm_read_word(art + sy * width + sx);
      if (color != 1) ui.fillRect(x + sx*scale, y + sy*scale, scale, scale, color);
    }
}

constexpr uint8_t APP_COUNT = 4;

void drawLauncherCard(uint8_t app, int x, bool focused) {
  if (focused) {
    ui.fillRoundRect(x-3, 55, 166, 148, 23, app == 2 ? 0x801F : CAMERA_CREAM);
    if (app == 2) ui.fillRoundRect(x-1, 57, 162, 144, 21, 0x3009);
  }
  uint16_t card = app == 0 ? APP_PURPLE : app == 1 ? 0xB800 : app == 2 ? ST77XX_WHITE : ST77XX_BLACK;
  ui.fillRoundRect(x, 58, 160, 142, 20, card);
  // Icons are centered on the cards.
  if (app == 0) drawCameraMark(x+43, 92, 74);
  else if (app == 1) drawArt(memoryMark, 48, x+24, 73, 112, true);
  else if (app == 2) {
    ui.setTextSize(1);
    ui.setTextColor(ST77XX_BLACK, ST77XX_WHITE);
    ui.setCursor(x + (160 - strlen("[insert avatar]")*6)/2, 126);
    ui.print("[insert avatar]");
  }
  else {
    // Keep the original head position and extend only the tail to the edge.
    for (int y = 0; y < 20; ++y) {
      uint16_t color = pgm_read_word(snakeCover + y*48);
      if (color != 1) ui.fillRect(x, 105+y*2, 32, 2, color);
    }
    drawLayer(snakeCover, 48, 20, x+32, 105, 2);
  }
}

void drawCarousel(uint8_t selected, int offset) {
  ui.fillRect(0, 48, 240, 160, ST77XX_BLACK);
  for (int slot = -1; slot <= 1; ++slot) {
    int app = (selected + slot + APP_COUNT) % APP_COUNT;
    drawLauncherCard(app, 40 + slot * 180 + offset, slot == 0);
  }
}

void showLauncher(uint8_t selected) {
  ui.fillScreen(ST77XX_BLACK);
  ui.setTextWrap(false);
  ui.setTextSize(2);
  ui.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  ui.setCursor(8, 8);
  ui.print("HOME");
  ui.setTextSize(1);
  ui.setCursor(166, 12);
  ui.print(DISPLAY_NAME);
  drawCarousel(selected, 0);
  ui.fillRect(0, 220, 240, 20, APP_PURPLE);
  ui.fillTriangle(8,230,15,225,15,235,CAMERA_CREAM);
  ui.fillTriangle(232,230,225,225,225,235,CAMERA_CREAM);
  ui.setTextSize(1);
  ui.setTextColor(CAMERA_CREAM, APP_PURPLE);
  ui.setCursor(87, 226);
  ui.print("CENTER: OPEN");
  presentFrame();
}

void slideLauncher(uint8_t oldSelection, int direction) {
  for (int step = 1; step <= 6; ++step) {
    drawCarousel(oldSelection, -direction * 180 * step / 6);
    presentFrame();
  }
}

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

void runPhotos() {
  uint8_t index = 0;
  showPhoto(index);
  while (true) {
    ButtonPress pressed = waitForButtonPress();
    if (pressed == BUTTON_CENTER) return;
    if (pressed == BUTTON_LEFT) index = (index + PHOTO_COUNT - 1) % PHOTO_COUNT;
    if (pressed == BUTTON_RIGHT) index = (index + 1) % PHOTO_COUNT;
    showPhoto(index);
  }
}

const uint16_t *const memoryTiles[] = {memoryApple, memorySnowman, memoryCookie};
constexpr uint8_t MAX_SEQUENCE = 32;
uint8_t sequence[MAX_SEQUENCE];

void drawMemoryBoard(int active, uint8_t round, const char *status) {
  bool watching = strcmp(status, "Watch the sequence") == 0;
  bool over = strcmp(status, "Game over") == 0;
  bool complete = strcmp(status, "Sequence complete!") == 0;
  const char *heading = watching ? "WATCH" : over ? "GAME OVER" :
                        complete ? "COMPLETE" : "YOUR TURN";
  uint16_t banner = watching ? 0xFC60 : (over ? 0xA800 : 0x07E0);
  ui.fillScreen(ST77XX_BLACK);
  ui.setTextWrap(false);
  ui.setTextSize(2);
  ui.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  ui.setCursor(8, 8);
  ui.print("MEMORY");
  ui.setCursor(144, 8);
  ui.print("R"); ui.print(round);

  // A persistent, high contrast banner makes the phase visible between flashes.
  ui.fillRoundRect(8, 32, 224, 44, 7, banner);
  ui.setTextSize(3);
  ui.setTextColor(ST77XX_BLACK, banner);
  int labelWidth = strlen(heading) * 18;
  ui.setCursor((240 - labelWidth) / 2, 42);
  ui.print(heading);

  for (int i = 0; i < 3; ++i) {
    int x = 12 + i * 76;
    uint16_t border = i == active ? ST77XX_YELLOW : 0x632C;
    ui.fillRect(x-3, 94, 70, 70, border);
    drawArt(memoryTiles[i], 40, x, 97, 64, false,
            (active >= 0 && i != active) || (watching && active < 0) ? 8 : 20);
    const char *labels[] = {"LEFT", "CENTER", "RIGHT"};
    ui.setTextSize(2);
    ui.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
    int textWidth = strlen(labels[i]) * 12;
    ui.setCursor(x + (64 - textWidth) / 2, 171);
    ui.print(labels[i]);
  }
  ui.setTextSize(2);
  ui.setTextColor(CAMERA_CREAM, ST77XX_BLACK);
  const char *hint = watching ? "Watch tiles" : over || complete ? "Play again?" : "Press buttons";
  ui.setCursor((240 - strlen(hint) * 12) / 2, 199);
  ui.print(hint);
  ui.setTextSize(1);
  ui.setCursor(8, 228);
  ui.print("Hold center to return home");
  presentFrame();
}

// In this game center is also a playable input. A long hold exits.
int waitMemoryInput() {
  while (true) {
    int key = -1;
    int pin = -1;
    if (digitalRead(BUTTON_1) == LOW) { key = 0; pin = BUTTON_1; }
    else if (digitalRead(BUTTON_3) == LOW) { key = 1; pin = BUTTON_3; }
    else if (digitalRead(BUTTON_2) == LOW) { key = 2; pin = BUTTON_2; }
    if (key < 0) { delay(5); continue; }
    delay(25);
    if (digitalRead(pin) != LOW) continue;
    uint32_t started = millis();
    while (digitalRead(pin) == LOW) {
      if (key == 1 && millis() - started >= 900) {
        ignoreCenterUntilRelease = true;
        return -1;
      }
      delay(5);
    }
    delay(25);
    return key;
  }
}

void runMemory() {
  uint8_t length = 1;
  sequence[0] = random(3);
  while (true) {
    drawMemoryBoard(-1, length, "Watch the sequence");
    delay(1000); // Time to read WATCH before the sequence starts.
    for (uint8_t i = 0; i < length; ++i) {
      drawMemoryBoard(sequence[i], length, "Watch the sequence");
      delay(550);
      drawMemoryBoard(-1, length, "Watch the sequence");
      delay(240);
    }
    drawMemoryBoard(-1, length, "Your turn");
    bool missed = false;
    for (uint8_t i = 0; i < length; ++i) {
      int key = waitMemoryInput();
      if (key < 0) return;
      drawMemoryBoard(key, length, "Your turn");
      delay(220);
      drawMemoryBoard(-1, length, "Your turn");
      if (key != sequence[i]) { missed = true; break; }
    }
    if (missed || length == MAX_SEQUENCE) {
      drawMemoryBoard(-1, length, missed ? "Game over" : "Sequence complete!");
      ui.fillRect(0, 195, 240, 23, ST77XX_BLACK);
      ui.setTextSize(1);
      ui.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
      ui.setCursor(12, 201);
      ui.print("CENTER: RESTART   L/R: HOME");
      presentFrame();
      while (true) {
        int key = waitMemoryInput();
        if (key != 1) return;
        length = 1;
        sequence[0] = random(3);
        break;
      }
    } else {
      sequence[length++] = random(3);
    }
  }
}


constexpr uint32_t LOVE_RESET_MS = 60UL * 60 * 1000;
uint32_t loveWindowStart = 0;
uint8_t petLove = 0;

bool refreshPetLove(uint32_t now) {
  bool reset = false;
  while ((uint32_t)(now - loveWindowStart) >= LOVE_RESET_MS) {
    loveWindowStart += LOVE_RESET_MS;
    petLove = 0;
    reset = true;
  }
  return reset;
}

void addPetLove(uint8_t amount) {
  int value = petLove + amount;
  petLove = value > 100 ? 100 : value;
}

void drawPet(PetMood mood, uint8_t action, bool alternate, bool blink, bool showHeart, uint8_t ballFrame) {
  ui.fillScreen(ST77XX_BLACK);
  ui.setTextWrap(false);
  ui.setTextSize(2);
  ui.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  ui.setCursor(8, 8);
  ui.print(DISPLAY_NAME);

  const char *moodText = mood == PET_SLEEP ? "Sleeping" :
                         mood == PET_FEED ? "Eating" :
                         mood == PET_PLAY || mood == PET_HAPPY ? "Happy" : "Ready";
  ui.setTextSize(1);
  ui.setTextColor(CAMERA_CREAM, ST77XX_BLACK);
  ui.setCursor(8, 29);
  ui.print(moodText);
  const uint8_t heartPixels[] = {0x6C, 0xFE, 0xFE, 0x7C, 0x38, 0x10};
  for (int y = 0; y < 6; ++y)
    for (int x = 0; x < 8; ++x)
      if (heartPixels[y] & (0x80 >> x))
        ui.fillRect(114+x*2, 26+y*2, 2, 2, 0xFB2C);
  ui.drawRoundRect(143, 26, 89, 13, 4, CAMERA_CREAM);
  ui.fillRoundRect(145, 28, 85, 9, 3, 0x3186);
  int filled = (85 * petLove) / 100;
  if (filled > 0) ui.fillRect(145, 28, filled, 9, 0xFB2C);

  ui.fillRoundRect(8, 43, 224, 132, 12, APP_PURPLE);
  ui.setTextSize(2);
  ui.setTextColor(CAMERA_CREAM, APP_PURPLE);
  ui.setCursor(36, 100);
  ui.print("[insert avatar]");
  if (mood == PET_PLAY) {
    const int ballX[] = {134,138,142,146,150,154,158,154,150,146,142,138};
    const int ballY[] = {110,99,89,80,76,80,91,103,113,120,124,119};
    drawArt(petPlayIcon, 48, ballX[ballFrame], ballY[ballFrame], 34, true);
  } else if (mood == PET_SLEEP) {
    drawArt(petSleepIcon, 48, 99, 64, 42, true);
  } else if (mood == PET_FEED) {
    drawArt(petApple, 40, 177, 99, 30, true);
  }

  const char *actions[] = {"FEED", "PLAY", "SLEEP"};
  for (int i = 0; i < 3; ++i) {
    int x = 6 + i * 76;
    uint16_t bg = i == action ? CAMERA_CREAM : APP_PURPLE;
    ui.fillRoundRect(x, 181, 72, 30, 5, bg);
    if (i == 0) drawArt(petApple, 40, x+2, 183, 26, true);
    else if (i == 1) drawArt(petPlayIcon, 48, x+2, 183, 26, true);
    else drawArt(petSleepIcon, 48, x+2, 183, 26, true);
    ui.setTextSize(1);
    ui.setTextColor(i == action ? ST77XX_BLACK : CAMERA_CREAM, bg);
    ui.setCursor(x+30, 192);
    ui.print(actions[i]);
  }
  ui.setTextSize(1);
  ui.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  ui.setCursor(8, 222); ui.print("L/R: SELECT  CENTER: DO");
  ui.setCursor(8, 232); ui.print("HOLD CENTER: HOME");
  presentFrame();
}

void runPet() {
  refreshPetLove(millis());
  uint8_t action = 0;
  PetMood mood = PET_IDLE;
  uint32_t moodStarted = millis(), lastDraw = 0;
  bool lastAlternate = false, lastBlink = false, lastHeart = false, redraw = true;
  uint8_t lastBallFrame = 255;
  const int pins[] = {BUTTON_1, BUTTON_3, BUTTON_2};
  bool raw[3] = {false, false, false};
  bool stable[3] = {false, false, false};
  uint32_t changed[3] = {millis(), millis(), millis()};
  uint32_t centerStarted = 0;
  bool centerHeld = false;
  while (true) {
    uint32_t now = millis();
    if (refreshPetLove(now)) redraw = true;
    for (int i = 0; i < 3; ++i) {
      bool down = digitalRead(pins[i]) == LOW;
      if (down != raw[i]) { raw[i] = down; changed[i] = now; }
      if (now - changed[i] < 25 || stable[i] == raw[i]) continue;
      stable[i] = raw[i];
      if (stable[i]) {
        if (i == 1) { centerStarted = now; centerHeld = false; }
        else { action = (action + (i == 0 ? 2 : 1)) % 3; redraw = true; }
      } else if (i == 1 && !centerHeld) {
        if (action == 0) { mood = PET_FEED; addPetLove(3); }
        else if (action == 1) { mood = PET_PLAY; addPetLove(2); }
        else if (mood == PET_SLEEP) { mood = PET_HAPPY; }
        else { mood = PET_SLEEP; addPetLove(4); }
        moodStarted = now;
        redraw = true;
      }
    }
    if (stable[1] && now - centerStarted >= 900) {
      ignoreCenterUntilRelease = true;
      return;
    }
    uint32_t age = now - moodStarted;
    if (mood == PET_FEED && age >= 2200) {
      mood = PET_HAPPY; moodStarted = now; redraw = true;
    } else if (mood == PET_PLAY && age >= 2200) {
      mood = PET_HAPPY; redraw = true;
    }
    bool alternate = ((now / 300) % 2) != 0;
    bool blink = (now % 3600) < 160;
    bool showHeart = (mood == PET_HAPPY || mood == PET_PLAY) && now - moodStarted < 1000;
    uint8_t ballFrame = (now / 120) % 11;
    if (mood == PET_PLAY && ballFrame != lastBallFrame) redraw = true;
    if (showHeart != lastHeart) redraw = true;
    if (mood == PET_FEED && alternate != lastAlternate) redraw = true;
    if (mood == PET_IDLE && blink != lastBlink) redraw = true;
    if (redraw && (lastDraw == 0 || now - lastDraw >= 40)) {
      drawPet(mood, action, alternate, blink, showHeart, ballFrame);
      lastDraw = now; lastAlternate = alternate; lastBlink = blink; lastHeart = showHeart; lastBallFrame = ballFrame; redraw = false;
    }
    delay(5);
  }
}

// Snake uses a 12 by 10 grid with 20-pixel cells.
constexpr int SNAKE_COLS = 12;
constexpr int SNAKE_ROWS = 10;
constexpr int SNAKE_MAX = SNAKE_COLS * SNAKE_ROWS;
const uint16_t *const snakeHeads[] = {snakeHead0, snakeHead1, snakeHead2, snakeHead3};
const uint16_t *const snakeBodies[] = {snakeBody0, snakeBody1, snakeBody2, snakeBody3};
const int snakeDX[] = {1, 0, -1, 0};
const int snakeDY[] = {0, 1, 0, -1};

void drawSnakeBoard(const uint8_t *xs, const uint8_t *ys, int length, int direction,
                    int appleX, int appleY, const char *message) {
  const uint16_t light = 0x9BB8, dark = 0x6993;
  // Each checker square is exactly one movement cell.
  for (int y = 0; y < SNAKE_ROWS; ++y)
    for (int x = 0; x < SNAKE_COLS; ++x)
      ui.fillRect(x*20, 24+y*20, 20, 20, ((x+y) & 1) ? dark : light);
  if (appleX >= 0) {
    // Leave a two-pixel margin around the centered apple.
    for (int y = 0; y < 18; ++y)
      for (int x = 0; x < 18; ++x) {
        uint16_t color = pgm_read_word(snakeApple + (y*20/18)*20 + x*20/18);
        if (color != 1) ui.drawPixel(appleX*20+1+x, 24+appleY*20+1+y, color);
      }
  }
  for (int i = length-1; i >= 0; --i) {
    int dir = direction;
    if (i > 0) {
      int dx = (int)xs[i-1] - xs[i], dy = (int)ys[i-1] - ys[i];
      dir = dx > 0 ? 0 : dx < 0 ? 2 : dy > 0 ? 1 : 3;
    }
    drawLayer(i == 0 ? snakeHeads[dir] : snakeBodies[dir], 20, 20,
              xs[i]*20, 24+ys[i]*20, 1);
  }
  ui.fillRect(0, 0, 240, 24, ST77XX_BLACK);
  ui.setTextSize(2);
  ui.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  ui.setCursor(8, 4); ui.print("SCORE "); ui.print(length-3);
  ui.fillRect(0, 224, 240, 16, ST77XX_BLACK);
  ui.setTextSize(1);
  ui.setCursor(8, 228); ui.print("L/R: TURN  CENTER: PAUSE");
  if (message) {
    ui.fillRoundRect(18, 82, 204, 76, 9, ST77XX_BLACK);
    ui.drawRoundRect(18, 82, 204, 76, 9, CAMERA_CREAM);
    ui.setTextSize(2);
    ui.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
    ui.setCursor((240 - strlen(message)*12)/2, 91); ui.print(message);
    ui.setTextSize(1);
    bool intro = strcmp(message, "SNAKE") == 0;
    if (intro) {
      ui.setCursor(48, 116); ui.print("L/R: TURN FROM HEAD");
    }
    const char *hint = intro ? "CENTER: START  HOLD: HOME" :
                       strcmp(message, "PAUSED") == 0 ? "CENTER: RESUME  HOLD: HOME" :
                       "CENTER: RESTART  HOLD: HOME";
    ui.setCursor((240 - strlen(hint)*6)/2, 138); ui.print(hint);
  }
  presentFrame();
}

bool placeSnakeApple(const uint8_t *xs, const uint8_t *ys, int length, int &ax, int &ay) {
  if (length >= SNAKE_MAX) { ax = -1; ay = -1; return false; }
  // Start at a random cell and scan until a free cell is found.
  int start = random(SNAKE_MAX);
  for (int n = 0; n < SNAKE_MAX; ++n) {
    int cell = (start+n) % SNAKE_MAX;
    int x = cell % SNAKE_COLS, y = cell / SNAKE_COLS;
    bool occupied = false;
    for (int i = 0; i < length; ++i)
      if (xs[i] == x && ys[i] == y) { occupied = true; break; }
    if (!occupied) { ax = x; ay = y; return true; }
  }
  ax = -1; ay = -1; return false;
}

const char *const snakeModes[] = {"EASY", "MEDIUM", "HARD"};
const uint16_t snakeModeColors[] = {ST77XX_YELLOW, 0xFD20, ST77XX_RED};

int chooseSnakeMode() {
  int selected = 0;
  while (true) {
    ui.fillScreen(ST77XX_BLACK);
    ui.setTextWrap(false);
    ui.setTextSize(2);
    ui.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
    ui.setCursor(8, 8); ui.print("SNAKE");
    ui.setCursor(8, 32); ui.print("DIFFICULTY");
    for (int i = 0; i < 3; ++i) {
      int y = 61 + i * 48;
      if (i == selected) ui.fillRoundRect(12, y-3, 216, 43, 7, ST77XX_WHITE);
      ui.fillRoundRect(16, y, 208, 37, 5, snakeModeColors[i]);
      ui.setTextColor(i == 2 ? ST77XX_WHITE : ST77XX_BLACK, snakeModeColors[i]);
      ui.setCursor((240 - strlen(snakeModes[i])*12)/2, y+10);
      ui.print(snakeModes[i]);
    }
    ui.setTextSize(1);
    ui.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
    ui.setCursor(21, 219); ui.print("L/R: SELECT  CENTER: PLAY");
    presentFrame();
    int key = waitMemoryInput();
    if (key < 0) return -1;
    if (key == 1) return selected;
    selected = (selected + (key == 0 ? 2 : 1)) % 3;
  }
}

uint32_t snakeStepDelay(int mode, int length) {
  const int base[] = {340, 240, 150};
  const int minimum[] = {230, 155, 85};
  int speed = base[mode] - (length - 3) * 2;
  return speed < minimum[mode] ? minimum[mode] : speed;
}

void runSnake() {
  int mode = chooseSnakeMode();
  if (mode < 0) return;
  uint8_t xs[SNAKE_MAX], ys[SNAKE_MAX];
  int length = 3, dir = 0, nextDir = 0, ax = 0, ay = 0;
  const int pins[] = {BUTTON_1, BUTTON_3, BUTTON_2};
  bool raw[3] = {false,false,false}, stable[3] = {false,false,false};
  uint32_t changed[3] = {millis(),millis(),millis()}, centerAt = 0;
  bool ready = false, paused = false, ended = false, turned = false;
  uint32_t lastMove = millis(), moveWait = 1000;
  auto resetGame = [&]() {
    length = 3; dir = nextDir = 0; turned = false; ended = paused = false;
    for (int i = 0; i < length; ++i) { xs[i] = 5-i; ys[i] = 5; }
    placeSnakeApple(xs, ys, length, ax, ay);
    lastMove = millis(); moveWait = 1000;
  };
  resetGame();
  drawSnakeBoard(xs, ys, length, dir, ax, ay, nullptr);
  while (true) {
    uint32_t now = millis();
    for (int i = 0; i < 3; ++i) {
      bool down = digitalRead(pins[i]) == LOW;
      if (down != raw[i]) { raw[i] = down; changed[i] = now; }
      if (now - changed[i] < 25 || stable[i] == raw[i]) continue;
      stable[i] = raw[i];
      if (i == 1) {
        if (stable[i]) { centerAt = now; continue; }
        // A long hold exits before release, so only short releases act here.
        if (ready || ended) {
          resetGame(); ready = false;
          drawSnakeBoard(xs, ys, length, dir, ax, ay, nullptr);
        } else {
          paused = !paused;
          lastMove = now;
          drawSnakeBoard(xs, ys, length, dir, ax, ay, paused ? "PAUSED" : nullptr);
        }
        continue;
      }
      if (!stable[i] || ready || paused || ended || turned) continue;
      // Turn left or right as seen from the snake's head. Reject any
      // turn into its body and accept at most one turn per movement step.
      int candidate = (dir + (i == 0 ? 3 : 1)) % 4;
      int tx = (int)xs[0] + snakeDX[candidate];
      int ty = (int)ys[0] + snakeDY[candidate];
      bool intoBody = false;
      for (int n = 1; n < length; ++n)
        if (xs[n] == tx && ys[n] == ty) { intoBody = true; break; }
      if (!intoBody) { nextDir = candidate; turned = true; }
    }
    if (stable[1] && now-centerAt >= 900) {
      ignoreCenterUntilRelease = true;
      return;
    }
    if (!ready && !paused && !ended && now-lastMove >= moveWait) {
      lastMove = now; moveWait = snakeStepDelay(mode, length);
      dir = nextDir; turned = false;
      int nx = (int)xs[0] + snakeDX[dir], ny = (int)ys[0] + snakeDY[dir];
      bool eating = nx == ax && ny == ay;
      bool collision = nx < 0 || nx >= SNAKE_COLS || ny < 0 || ny >= SNAKE_ROWS;
      for (int i = 0; i < length - (eating ? 0 : 1); ++i)
        if (xs[i] == nx && ys[i] == ny) collision = true;
      if (collision) {
        ended = true;
        drawSnakeBoard(xs, ys, length, dir, ax, ay, "GAME OVER");
        continue;
      }
      if (eating && length < SNAKE_MAX) ++length;
      for (int i = length-1; i > 0; --i) { xs[i] = xs[i-1]; ys[i] = ys[i-1]; }
      xs[0] = nx; ys[0] = ny;
      if (eating && !placeSnakeApple(xs, ys, length, ax, ay)) {
        ended = true; drawSnakeBoard(xs, ys, length, dir, ax, ay, "YOU WIN");
      } else drawSnakeBoard(xs, ys, length, dir, ax, ay, nullptr);
    }
    delay(5);
  }
}

void runHomeScreen() {
  uint8_t selected = 0;
  showLauncher(selected);
  while (true) {
    ButtonPress pressed = waitForButtonPress();
    if (pressed == BUTTON_LEFT || pressed == BUTTON_RIGHT) {
      int direction = pressed == BUTTON_RIGHT ? 1 : -1;
      slideLauncher(selected, direction);
      selected = (selected + APP_COUNT + direction) % APP_COUNT;
    } else if (pressed == BUTTON_CENTER) {
      if (selected == 0) runPhotos();
      else if (selected == 1) runMemory();
      else if (selected == 2) runPet();
      else runSnake();
    }
    showLauncher(selected);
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
  // The launcher and photo app run from setup().
}
