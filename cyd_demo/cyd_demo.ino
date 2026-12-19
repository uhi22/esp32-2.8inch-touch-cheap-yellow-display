// CYD demo - step 1: pages with colors, fonts, shapes and a touch test.
// Board: ESP32-2432S028R, landscape 320x240.
// Navigation: tap the left edge = previous page, right edge = next page.

#include "LGFX_CYD.h"

static LGFX_CYD lcd;

// ---------- Layout ----------
static const int SCREEN_W = 320;
static const int SCREEN_H = 240;
static const int HEADER_H = 24;
static const int NAV_ZONE = 64;   // width of the left/right tap zones

static const uint16_t HEADER_BG = lcd.color565(20, 40, 90);

// ---------- Helpers ----------

// Hue 0..359, saturation and value 0..255 -> RGB565
static uint16_t hsv565(int h, uint8_t s, uint8_t v)
{
  h %= 360;
  uint8_t region = h / 60;
  uint16_t rem = (h % 60) * 255 / 60;
  uint8_t p = (v * (255 - s)) / 255;
  uint8_t q = (v * (255 - (s * rem) / 255)) / 255;
  uint8_t t = (v * (255 - (s * (255 - rem)) / 255)) / 255;
  uint8_t r, g, b;
  switch (region) {
    case 0:  r = v; g = t; b = p; break;
    case 1:  r = q; g = v; b = p; break;
    case 2:  r = p; g = v; b = t; break;
    case 3:  r = p; g = q; b = v; break;
    case 4:  r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
  }
  return lcd.color565(r, g, b);
}

// Black or white text, whichever is readable on the given background
static uint16_t textColorFor(uint16_t bg)
{
  uint8_t r = (bg >> 11) << 3, g = ((bg >> 5) & 0x3F) << 2, b = (bg & 0x1F) << 3;
  return (r * 299 + g * 587 + b * 114) / 1000 > 140 ? TFT_BLACK : TFT_WHITE;
}

static void drawHeader(int page, int count, const char* title)
{
  lcd.fillRect(0, 0, SCREEN_W, HEADER_H, HEADER_BG);
  lcd.setFont(&fonts::Font2);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextDatum(middle_left);
  lcd.drawString("<", 8, HEADER_H / 2);
  lcd.setTextDatum(middle_right);
  lcd.drawString(">", SCREEN_W - 8, HEADER_H / 2);

  char buf[40];
  snprintf(buf, sizeof(buf), "%d/%d  %s", page + 1, count, title);
  lcd.setTextDatum(middle_center);
  lcd.drawString(buf, SCREEN_W / 2, HEADER_H / 2);
}

// ---------- Page: Colors ----------
static void pageColors()
{
  lcd.setFont(&fonts::Font0);
  lcd.setTextColor(TFT_LIGHTGREY);
  lcd.setTextDatum(top_left);

  // Rainbow band
  lcd.drawString("HSV rainbow", 4, 28);
  for (int x = 0; x < SCREEN_W; x++) {
    lcd.drawFastVLine(x, 38, 26, hsv565(x * 360 / SCREEN_W, 255, 255));
  }

  // RGB and gray ramps
  const char* names[] = { "R", "G", "B", "W" };
  for (int row = 0; row < 4; row++) {
    int y = 70 + row * 16;
    lcd.setTextColor(TFT_LIGHTGREY);
    lcd.drawString(names[row], 4, y + 3);
    for (int x = 16; x < SCREEN_W; x++) {
      uint8_t v = (x - 16) * 255 / (SCREEN_W - 17);
      uint16_t c = row == 0 ? lcd.color565(v, 0, 0)
                 : row == 1 ? lcd.color565(0, v, 0)
                 : row == 2 ? lcd.color565(0, 0, v)
                 :            lcd.color565(v, v, v);
      lcd.drawFastVLine(x, y, 13, c);
    }
  }

  // Named color swatches, 2 rows x 6
  struct Swatch { uint16_t color; const char* name; };
  const Swatch sw[] = {
    { TFT_RED, "RED" },       { TFT_ORANGE, "ORANGE" }, { TFT_YELLOW, "YELLOW" },
    { TFT_GREEN, "GREEN" },   { TFT_CYAN, "CYAN" },     { TFT_BLUE, "BLUE" },
    { TFT_MAGENTA, "MAGENTA"},{ TFT_PURPLE, "PURPLE" }, { TFT_PINK, "PINK" },
    { TFT_BROWN, "BROWN" },   { TFT_NAVY, "NAVY" },     { TFT_SILVER, "SILVER" },
  };
  const int cols = 6, w = SCREEN_W / cols, h = 34, y0 = 136;
  lcd.setTextDatum(middle_center);
  for (int i = 0; i < 12; i++) {
    int x = (i % cols) * w, y = y0 + (i / cols) * (h + 2);
    lcd.fillRoundRect(x + 2, y, w - 4, h, 5, sw[i].color);
    lcd.setTextColor(textColorFor(sw[i].color));
    lcd.drawString(sw[i].name, x + w / 2, y + h / 2);
  }

  lcd.setTextColor(TFT_DARKGREY);
  lcd.setTextDatum(bottom_center);
  lcd.drawString("Tap right edge for next page", SCREEN_W / 2, SCREEN_H - 2);
}

// ---------- Page: Fonts ----------
static void pageFonts()
{
  struct Line { const lgfx::IFont* font; uint16_t color; const char* text; int y; };
  const Line lines[] = {
    { &fonts::Font0,                     TFT_WHITE,       "Font0  GLCD 6x8  ABCxyz 0123456789",  28 },
    { &fonts::Font2,                     TFT_LIGHTGREY,   "Font2  16 px  The quick brown fox",   38 },
    { &fonts::Font4,                     TFT_CYAN,        "Font4  26 px  Hello",                 56 },
    { &fonts::FreeSans12pt7b,            TFT_YELLOW,      "FreeSans 12pt",                       84 },
    { &fonts::FreeSerifBoldItalic12pt7b, TFT_ORANGE,      "FreeSerif Bold Italic",              110 },
    { &fonts::FreeMonoBold12pt7b,        TFT_GREEN,       "FreeMono Bold",                      136 },
    { &fonts::Orbitron_Light_24,         TFT_SKYBLUE,     "Orbitron Light",                     162 },
  };
  lcd.setTextDatum(top_left);
  for (const Line& l : lines) {
    lcd.setFont(l.font);
    lcd.setTextColor(l.color);
    lcd.drawString(l.text, 4, l.y);
  }

  // 7-segment style digits and a script font at the bottom
  lcd.setFont(&fonts::Font7);
  lcd.setTextColor(TFT_RED);
  lcd.drawString("12:34", 4, 190);

  lcd.setFont(&fonts::Yellowtail_32);
  lcd.setTextColor(TFT_PINK);
  lcd.setTextDatum(bottom_right);
  lcd.drawString("Script font", SCREEN_W - 6, SCREEN_H - 6);

  // Scaled text
  lcd.setFont(&fonts::Font0);
  lcd.setTextSize(2);
  lcd.setTextColor(TFT_VIOLET);
  lcd.setTextDatum(top_right);
  lcd.drawString("Size x2", SCREEN_W - 6, 190);
  lcd.setTextSize(1);
}

// ---------- Page: Shapes ----------
static void pageShapes()
{
  const int cw = SCREEN_W / 3, ch = (SCREEN_H - HEADER_H) / 2;
  auto cx = [&](int col) { return col * cw + cw / 2; };
  auto cy = [&](int row) { return HEADER_H + row * ch + ch / 2; };

  // 1: line fan
  for (int i = 0; i <= 16; i++) {
    int x = 6 + i * (cw - 12) / 16;
    lcd.drawLine(6, HEADER_H + ch - 6, x, HEADER_H + 6, hsv565(i * 22, 255, 255));
  }

  // 2: concentric circles
  for (int r = 46, i = 0; r > 0; r -= 6, i++) {
    lcd.fillCircle(cx(1), cy(0), r, hsv565(i * 40, 200, 255));
  }

  // 3: arc gauge
  lcd.fillArc(cx(2), cy(0), 30, 44, 135, 405, TFT_DARKGREY);
  lcd.fillArc(cx(2), cy(0), 30, 44, 135, 135 + 270 * 3 / 4, TFT_GREEN);
  lcd.setFont(&fonts::Font4);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextDatum(middle_center);
  lcd.drawString("75%", cx(2), cy(0));

  // 4: nested rounded rectangles
  for (int i = 0; i < 5; i++) {
    int m = 8 + i * 9;
    lcd.drawRoundRect(cx(0) - (cw / 2 - m), cy(1) - (ch / 2 - m),
                      cw - 2 * m, ch - 2 * m, 8, hsv565(180 + i * 30, 255, 255));
  }
  lcd.fillRoundRect(cx(0) - 12, cy(1) - 8, 24, 16, 4, TFT_WHITE);

  // 5: triangles
  lcd.fillTriangle(cx(1), cy(1) - 42, cx(1) - 46, cy(1) + 40, cx(1) + 46, cy(1) + 40, TFT_ORANGE);
  lcd.fillTriangle(cx(1), cy(1) + 30, cx(1) - 24, cy(1) - 12, cx(1) + 24, cy(1) - 12, TFT_NAVY);
  lcd.drawTriangle(cx(1), cy(1) - 42, cx(1) - 46, cy(1) + 40, cx(1) + 46, cy(1) + 40, TFT_WHITE);

  // 6: ellipses and smooth wide lines
  lcd.fillEllipse(cx(2), cy(1), 44, 24, TFT_PURPLE);
  lcd.drawEllipse(cx(2), cy(1), 48, 30, TFT_MAGENTA);
  lcd.drawWideLine(cx(2) - 40, cy(1) + 40, cx(2) + 40, cy(1) - 40, 3.0f, TFT_YELLOW);
  lcd.drawGradientLine(cx(2) - 40, cy(1) - 40, cx(2) + 40, cy(1) + 40, TFT_CYAN, TFT_RED);

  // grid lines between the cells
  lcd.drawFastVLine(cw, HEADER_H, SCREEN_H - HEADER_H, TFT_DARKGREY);
  lcd.drawFastVLine(2 * cw, HEADER_H, SCREEN_H - HEADER_H, TFT_DARKGREY);
  lcd.drawFastHLine(0, HEADER_H + ch, SCREEN_W, TFT_DARKGREY);
}

// ---------- Page: Touch test ----------
static void drawTouchInfo(int32_t x, int32_t y, int rx, int ry)
{
  char buf[48];
  snprintf(buf, sizeof(buf), "x=%3ld y=%3ld  raw=%4d,%4d", (long)x, (long)y, rx, ry);
  lcd.setFont(&fonts::Font2);
  lcd.setTextDatum(bottom_center);
  lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  lcd.setTextPadding(220);
  lcd.drawString(buf, SCREEN_W / 2, SCREEN_H - 2);
  lcd.setTextPadding(0);
}

static void pageTouch()
{
  // Show the navigation zones
  for (int y = HEADER_H; y < SCREEN_H; y += 6) {
    lcd.drawFastVLine(NAV_ZONE, y, 3, TFT_DARKGREY);
    lcd.drawFastVLine(SCREEN_W - NAV_ZONE, y, 3, TFT_DARKGREY);
  }
  lcd.setFont(&fonts::Font2);
  lcd.setTextColor(TFT_DARKGREY);
  lcd.setTextDatum(middle_center);
  lcd.drawString("prev", NAV_ZONE / 2, SCREEN_H / 2);
  lcd.drawString("next", SCREEN_W - NAV_ZONE / 2, SCREEN_H / 2);
  lcd.drawString("Draw here", SCREEN_W / 2, HEADER_H + 14);
  lcd.drawString("Tap title to clear", SCREEN_W / 2, HEADER_H + 30);
  drawTouchInfo(0, 0, 0, 0);
}

static void showPage(int page);
static int currentPage = 0;

static void touchTouch(int32_t x, int32_t y, bool newPress)
{
  if (newPress && y < HEADER_H) {
    showPage(currentPage);                   // clear
  } else if (y >= HEADER_H) {
    lgfx::touch_point_t raw;
    lcd.getTouchRaw(&raw, 1);
    lcd.fillCircle(x, y, 3, TFT_CYAN);
    drawTouchInfo(x, y, raw.x, raw.y);
  }
}

// ---------- Page: Light sensor + RGB LED ----------
static const int PIN_LDR   = 34;
static const int PIN_LED_R = 4;              // RGB LED, active LOW
static const int PIN_LED_G = 16;
static const int PIN_LED_B = 17;
static const int LED_FREQ  = 12000;          // same timer settings as backlight
static const int LED_BITS  = 9;

static uint8_t ledRGB[3]    = { 0, 0, 0 };
static bool    autoBacklight = false;
static int     ldrMin = 4095, ldrMax = 0;

static const int SL_X = 86, SL_W = 140, SL_H = 18;   // sliders (inside nav zones)
static const int SL_Y[3] = { 134, 162, 190 };
static const int BTN_X = 100, BTN_Y = 84, BTN_W = 120, BTN_H = 24;

static void setLed(uint8_t r, uint8_t g, uint8_t b)
{
  const int maxDuty = (1 << LED_BITS) - 1;
  // active LOW: duty max = off
  ledcWrite(PIN_LED_R, maxDuty - r * maxDuty / 255);
  ledcWrite(PIN_LED_G, maxDuty - g * maxDuty / 255);
  ledcWrite(PIN_LED_B, maxDuty - b * maxDuty / 255);
}

static void drawSlider(int i)
{
  const uint16_t colors[3] = { TFT_RED, TFT_GREEN, TFT_BLUE };
  const char* names[3] = { "R", "G", "B" };
  int y = SL_Y[i];
  int fill = ledRGB[i] * SL_W / 255;
  lcd.fillRect(SL_X, y, fill, SL_H, colors[i]);
  lcd.fillRect(SL_X + fill, y, SL_W - fill, SL_H, TFT_DARKGREY);
  lcd.drawRect(SL_X - 1, y - 1, SL_W + 2, SL_H + 2, TFT_LIGHTGREY);

  char buf[8];
  lcd.setFont(&fonts::Font2);
  lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  lcd.setTextDatum(middle_left);
  lcd.setTextPadding(0);
  lcd.drawString(names[i], SL_X - 14, y + SL_H / 2);
  snprintf(buf, sizeof(buf), "%3d", ledRGB[i]);
  lcd.setTextPadding(30);
  lcd.drawString(buf, SL_X + SL_W + 6, y + SL_H / 2);
  lcd.setTextPadding(0);
}

static void drawLedPreview()
{
  uint16_t c = lcd.color565(ledRGB[0], ledRGB[1], ledRGB[2]);
  lcd.fillRoundRect(SL_X, 214, SL_W, 22, 4, c);
  lcd.drawRoundRect(SL_X, 214, SL_W, 22, 4, TFT_LIGHTGREY);
  char buf[10];
  snprintf(buf, sizeof(buf), "#%02X%02X%02X", ledRGB[0], ledRGB[1], ledRGB[2]);
  lcd.setFont(&fonts::Font2);
  lcd.setTextColor(textColorFor(c));
  lcd.setTextDatum(middle_center);
  lcd.drawString(buf, SL_X + SL_W / 2, 225);
}

static void drawAutoButton()
{
  uint16_t bg = autoBacklight ? TFT_DARKGREEN : TFT_DARKGREY;
  lcd.fillRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 6, bg);
  lcd.setFont(&fonts::Font2);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextDatum(middle_center);
  lcd.drawString(autoBacklight ? "Auto light: ON" : "Auto light: OFF",
                 BTN_X + BTN_W / 2, BTN_Y + BTN_H / 2);
}

static void pageLight()
{
  lcd.setFont(&fonts::Font0);
  lcd.setTextColor(TFT_LIGHTGREY);
  lcd.setTextDatum(top_left);
  lcd.drawString("Light sensor (GPIO 34)  - higher = darker", 70, 30);
  lcd.drawString("RGB LED (GPIO 4/16/17)", 70, 120);
  drawAutoButton();
  for (int i = 0; i < 3; i++) drawSlider(i);
  drawLedPreview();
}

static void tickLight()
{
  static uint32_t last = 0;
  if (millis() - last < 200) return;
  last = millis();

  int raw = analogRead(PIN_LDR);
  if (raw < ldrMin) ldrMin = raw;
  if (raw > ldrMax) ldrMax = raw;

  char buf[48];
  snprintf(buf, sizeof(buf), "raw %4d   min %4d  max %4d", raw, ldrMin, ldrMax);
  lcd.setFont(&fonts::Font2);
  lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  lcd.setTextDatum(top_left);
  lcd.setTextPadding(180);
  lcd.drawString(buf, 70, 42);
  lcd.setTextPadding(0);

  // bar, scaled to the range seen so far
  const int bx = 70, by = 62, bw = 180, bh = 12;
  int span = ldrMax - ldrMin;
  int fill = span > 0 ? (raw - ldrMin) * bw / span : 0;
  lcd.fillRect(bx, by, fill, bh, TFT_YELLOW);
  lcd.fillRect(bx + fill, by, bw - fill, bh, TFT_NAVY);
}

static void touchLight(int32_t x, int32_t y, bool newPress)
{
  if (newPress && x >= BTN_X && x < BTN_X + BTN_W && y >= BTN_Y && y < BTN_Y + BTN_H) {
    autoBacklight = !autoBacklight;
    if (!autoBacklight) lcd.setBrightness(200);
    drawAutoButton();
    return;
  }
  for (int i = 0; i < 3; i++) {
    if (y >= SL_Y[i] - 6 && y < SL_Y[i] + SL_H + 6 && x >= SL_X - 4 && x < SL_X + SL_W + 4) {
      int v = (x - SL_X) * 255 / SL_W;
      ledRGB[i] = constrain(v, 0, 255);
      setLed(ledRGB[0], ledRGB[1], ledRGB[2]);
      drawSlider(i);
      drawLedPreview();
    }
  }
}

// Runs on every page: backlight follows the light sensor if enabled
static void updateAutoBacklight()
{
  static uint32_t last = 0;
  if (!autoBacklight || millis() - last < 100) return;
  last = millis();
  int raw = analogRead(PIN_LDR);
  int span = max(ldrMax - ldrMin, 1);
  // bright room (low value) -> full brightness, dark (high value) -> dim
  int b = 255 - (raw - ldrMin) * 225 / span;
  lcd.setBrightness(constrain(b, 30, 255));
}

// ---------- Page list ----------
struct Page {
  const char* title;
  void (*draw)();                                   // draw the whole page
  void (*onTouch)(int32_t x, int32_t y, bool newPress); // touch in the middle area (optional)
  void (*tick)();                                   // called every loop (optional)
};
static const Page pages[] = {
  { "Colors",        pageColors, nullptr,    nullptr },
  { "Fonts",         pageFonts,  nullptr,    nullptr },
  { "Shapes",        pageShapes, nullptr,    nullptr },
  { "Touch test",    pageTouch,  touchTouch, nullptr },
  { "Light & LED",   pageLight,  touchLight, tickLight },
};
static const int PAGE_COUNT = sizeof(pages) / sizeof(pages[0]);

static bool wasTouched = false;

static void showPage(int page)
{
  currentPage = (page + PAGE_COUNT) % PAGE_COUNT;
  lcd.startWrite();
  lcd.fillScreen(TFT_BLACK);
  drawHeader(currentPage, PAGE_COUNT, pages[currentPage].title);
  pages[currentPage].draw();
  lcd.endWrite();
  Serial.printf("Page %d: %s\n", currentPage + 1, pages[currentPage].title);
}

void setup()
{
  Serial.begin(115200);
  delay(200);
  Serial.println("\nCYD demo");

  lcd.init();
  lcd.setRotation(1);          // landscape, 320x240
  lcd.setBrightness(200);

  // Light sensor: 0 dB attenuation gives more range for this weak LDR circuit
  analogSetPinAttenuation(PIN_LDR, ADC_0db);

  // RGB LED: PWM, start with LED off
  ledcAttach(PIN_LED_R, LED_FREQ, LED_BITS);
  ledcAttach(PIN_LED_G, LED_FREQ, LED_BITS);
  ledcAttach(PIN_LED_B, LED_FREQ, LED_BITS);
  setLed(0, 0, 0);

  showPage(0);
}

void loop()
{
  int32_t x, y;
  bool touched = lcd.getTouch(&x, &y);
  const Page& p = pages[currentPage];

  if (touched) {
    bool newPress = !wasTouched;
    bool inMiddle = x >= NAV_ZONE && x < SCREEN_W - NAV_ZONE;

    if (newPress && x < NAV_ZONE) {
      showPage(currentPage - 1);
    } else if (newPress && x >= SCREEN_W - NAV_ZONE) {
      showPage(currentPage + 1);
    } else if (inMiddle && p.onTouch) {
      p.onTouch(x, y, newPress);
    }
  }
  wasTouched = touched;

  if (pages[currentPage].tick) pages[currentPage].tick();
  updateAutoBacklight();

  static uint32_t lastLog = 0;
  if (millis() - lastLog > 2000) {
    lastLog = millis();
    Serial.printf("LDR %d\n", analogRead(PIN_LDR));
  }
  delay(15);
}
