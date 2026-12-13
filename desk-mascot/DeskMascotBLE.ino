/*
  DESK MASCOT - Bluetooth edition
  UNO R4 WiFi + GC9A01 1.28" round screen + green Digital & Analog IO board
  Phone remote: tanmay-shivsharan.vercel.app/mascot-remote.html  (open it in Bluefy on iPhone)

  SW1 time (again: binary clock)   SW2 date, hold 1 s: next eye colour
  SW3 temperature, hold 1 s: mute  SW4 pet (3 quick = love), hold 1 s: surprise
  Dark room: scared, then eyes closed.  Wave over LDR: happy.  Flicker: dizzy.
  TV remote: surprised.  Knob: look around.  5 min alone: bored.  00-06 h: short naps.

  Wiring  Screen: SCL D13  SDA D11  CS D10  DC D9  RST D8  VCC 3.3V  GND
          Board:  TSOP D2  SW1-4 D3-D6  BUZZER D7  POT A0  LDR A1  LM35 A2  5V  GND
  Libraries: Adafruit GC9A01A, Adafruit GFX, ArduinoBLE

  Crash safety: Bluetooth callbacks only queue data (all drawing happens in loop()),
  and the colour is saved only while no phone is connected.
*/
#include "RTC.h"
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include <ArduinoBLE.h>
#include <EEPROM.h>

// ---------------- settings ----------------
const uint32_t SPI_HZ = 8000000;     // 4000000 if the picture looks broken
const bool  LDR_INVERT = false;      // true if covering the LDR makes the number go UP
const float TEMP_NOW   = 23.0;       // room temperature at power-on (calibrates the LM35)
const unsigned long BORED_AFTER = 300000, COOLDOWN = 10000;

// ---------------- pins + types ----------------
const int TSOP = 2, SW[4] = {3, 4, 5, 6}, BUZ = 7, POT = A0, LDR = A1, LM35 = A2;
// mood numbers must match the phone page (HOT and COLD are unused)
enum Mood { NORMAL, HAPPY, LOVE, SLEEPY, HOT, COLD, SURPRISED, DIZZY, CONFUSED, SCARED, HIDING, BORED, LISTENING, NMOODS };
enum Mode { M_EYES, M_TIME, M_DATE, M_TEMP, M_MSG, M_BINARY, M_PIC };

Adafruit_GC9A01A tft(10, 9, 8);
const int EW = 80, EH = 96, EYE_X[2] = {75, 165}, EYE_Y = 115;
GFXcanvas16 eyeBuf(EW, EH);          // one eye is drawn here, then copied to the screen

BLEService svc("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0001");
BLECharacteristic cmdCh ("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0002", BLEWrite | BLEWriteWithoutResponse, 20);
BLECharacteristic statCh("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0003", BLERead | BLENotify, 32);
BLECharacteristic imgCh ("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0004", BLEWrite | BLEWriteWithoutResponse, 180);

uint16_t BLACK, WHITE, PINK, MAIN, DIM, LIGHT;
int imin(int a, int b) { return a < b ? a : b; }
int imax(int a, int b) { return a > b ? a : b; }

// ---------------- colour themes ----------------
const char *THEME[5] = {"AMBER", "BLUE", "CORAL", "LILAC", "GREEN"};
const uint8_t COL[5][3]   = {{255,165,30}, {60,170,255}, {255,110,90}, {200,150,255}, {120,240,140}};
const uint8_t SCARE[5][3] = {{170,210,255}, {255,240,150}, {160,240,255}, {180,255,210}, {225,190,255}};
int theme = 0;
unsigned long saveAt = 0;            // when to save the colour (0 = nothing to save)

void setTheme(int t) {
  theme = t;
  const uint8_t *c = COL[t];
  MAIN  = tft.color565(c[0], c[1], c[2]);
  DIM   = tft.color565(c[0] * 43 / 100, c[1] * 43 / 100, c[2] * 43 / 100);
  LIGHT = tft.color565((c[0] + 510) / 3, (c[1] + 510) / 3, (c[2] + 510) / 3);
}

// ---------------- sound (silent when muted or at night) ----------------
bool muted = false;
int hourNow() { RTCTime t; RTC.getTime(t); return t.getHour(); }
bool quiet() { return muted || hourNow() < 6; }
void beep(int f, int ms) { if (quiet()) return; tone(BUZ, f, ms); delay(ms); noTone(BUZ); }
void sweep(int a, int b, int step) { if (quiet()) return; for (int f = a; step > 0 ? f < b : f > b; f += step) { tone(BUZ, f, 15); delay(15); } noTone(BUZ); }
void chirp()   { beep(1800, 40); beep(2400, 60); }
void loveSnd() { beep(1300, 70); beep(1700, 70); beep(2100, 120); }
void gasp()    { beep(2000, 30); beep(2600, 50); }

// ---------------- moods ----------------
unsigned long until[NMOODS];          // a mood is "on" until this time
Mood mood = NORMAL, lastMood = NORMAL, cycleMood = NORMAL;
unsigned long cycleUntil = 0, lastInteract = 0, napUntil = 0, nextNap = 0, nextYawn = 0, darkAt = 0;
bool napping = false, isDark = false, skipScared = false, wasSpecial = false;
int voiceLevel = 0;

void hold(Mood m, unsigned long ms) { until[m] = millis() + ms; }
bool on(Mood m) { return millis() < until[m]; }

void interact() {                      // someone is here: wake up / cheer up
  if (mood == SLEEPY) { napping = false; until[SLEEPY] = 0; nextNap = millis() + random(40000, 90000); hold(SURPRISED, 1200); }
  else if (mood == BORED) { hold(HAPPY, 3000); chirp(); }
  lastInteract = millis();
}

Mood pickMood() {
  unsigned long now = millis();
  int h = hourNow();
  bool special = isDark || napping;
  for (int m = 0; m < NMOODS; m++) if (now < until[m]) special = true;
  if (wasSpecial && !special) { cycleMood = NORMAL; cycleUntil = now + random(4000, 7000); }   // calm down first
  wasSpecial = special;

  const Mood order[] = {LOVE, SURPRISED, DIZZY};
  for (Mood m : order) if (on(m)) return m;
  if (isDark) return (!skipScared && now - darkAt < 3000) ? SCARED : HIDING;
  if (on(CONFUSED))  return CONFUSED;               // peeking after the dark
  if (on(LISTENING)) return LISTENING;
  if (h < 6) {                                      // night: short naps, long awake gaps
    if (napping && now > napUntil) { napping = false; nextNap = now + random(40000, 90000); }
    if (!napping && now >= nextNap) { napping = true; napUntil = now + random(5000, 8000); }
    if (napping) return SLEEPY;
  } else napping = false;
  if (h == 23 && now >= nextYawn) { hold(SLEEPY, 3000); nextYawn = now + random(120000, 300000); }
  if (on(SLEEPY)) return SLEEPY;
  if (on(HAPPY))  return HAPPY;
  if (now - lastInteract > BORED_AFTER) return BORED;
  if (now > cycleUntil) {                           // normal 60 %, happy 30 %, confused 10 %
    int r = random(100);
    cycleMood = r < 60 ? NORMAL : r < 90 ? HAPPY : (cycleMood == CONFUSED ? NORMAL : CONFUSED);
    cycleUntil = now + (cycleMood == NORMAL ? random(20000, 60000) : cycleMood == HAPPY ? random(8000, 15000) : random(3000, 5000));
  }
  return cycleMood;
}

// ---------------- sensors ----------------
float tempC = 25, tempOff = 0, light = 500, base = 500, slow = 500;
int potVal = 512, lastPot = 512;
unsigned long potAt = 0, darkSince = 0, lastDarkEnd = 0, shadowAt = 0, shadows[4];
unsigned long cdIR = 0, cdDizzy = 0, cdWave = 0, cdLight = 0, cdNoise = 0;
bool inShadow = false;
int shIdx = 0;
volatile bool irFlag = false;
void irISR() { irFlag = true; }

bool ready(unsigned long &last) {      // same trigger is ignored for 10 s
  if (last && millis() - last < COOLDOWN) return false;
  last = millis(); return true;
}

float readLight() { int r = analogRead(LDR); return LDR_INVERT ? 1023 - r : r; }
float readTemp()  { long s = 0; for (int i = 0; i < 8; i++) s += analogRead(LM35); return s / 8.0 * 500.0 / 1024.0; }

void readSensors() {
  static unsigned long t = 0;
  unsigned long now = millis();
  if (now - t < 50) return;
  t = now;
  tempC = tempC * 0.9 + (readTemp() + tempOff) * 0.1;
  light = light * 0.6 + readLight() * 0.4;
  base += (light - base) * (light > base ? 0.05 : 0.00003);
  if (light > slow * 1.5 + 40 && ready(cdLight)) interact();       // room lit up
  slow += (light - slow) * 0.02;

  if (!isDark) {                                                    // dark for 2 s
    darkSince = light < base * 0.25 ? (darkSince ? darkSince : now) : 0;
    if (darkSince && now - darkSince > 2000) {
      isDark = true; darkAt = now;
      skipScared = hourNow() < 6 || (lastDarkEnd && now - lastDarkEnd < COOLDOWN);
    }
  } else if (light > base * 0.45) { isDark = false; darkSince = 0; lastDarkEnd = now; hold(CONFUSED, 2000); }

  bool shadow = light < base * 0.7 && !isDark;                      // wave = happy, flicker = dizzy
  if (shadow && !inShadow) {
    inShadow = true; shadowAt = now; shadows[shIdx++ % 4] = now;
    int n = 0; for (int i = 0; i < 4; i++) if (now - shadows[i] < 1500) n++;
    if (n >= 3 && !on(DIZZY) && ready(cdDizzy)) { interact(); hold(DIZZY, 2500); sweep(400, 1600, 100); }
  } else if (!shadow && inShadow) {
    inShadow = false;
    if (now - shadowAt < 800 && !on(DIZZY) && ready(cdWave)) { interact(); hold(HAPPY, 2500); chirp(); }
  }
  potVal = analogRead(POT);
  if (abs(potVal - lastPot) > 30) { lastPot = potVal; potAt = now; interact(); }
}

// ---------------- buttons ----------------
int btnIdle[4], shortP = -1, longP = -1;
bool down[4], fired[4];
unsigned long btnT[4];

void pollButtons() {
  shortP = longP = -1;
  unsigned long now = millis();
  for (int i = 0; i < 4; i++) {
    bool p = digitalRead(SW[i]) != btnIdle[i];
    if (p && !down[i] && now - btnT[i] > 30) { down[i] = true; btnT[i] = now; fired[i] = false; }
    else if (p && down[i] && !fired[i] && now - btnT[i] > 1000) { fired[i] = true; longP = i; interact(); }
    else if (!p && down[i] && now - btnT[i] > 30) { down[i] = false; btnT[i] = now; if (!fired[i]) { shortP = i; interact(); } }
  }
}

// ---------------- eyes ----------------
float T, lookX, lookY, blink, pulse, curW[2] = {56, 56}, curH[2] = {64, 64}, curOY[2];
float phoneLX, phoneLY;
unsigned long phoneLookAt = 0;
uint8_t eR, eG, eB;
uint16_t eyeCol(float k) { k = k > 1 ? 1 : k; return tft.color565(eR * k, eG * k, eB * k); }

void roundEye(int cx, int cy, int w, int h, float shut) {
  int x = cx - w / 2, y = cy - h / 2, r = imin(14, h / 2);
  eyeBuf.fillRoundRect(x - 4, y - 4, w + 8, h + 8, r + 4, eyeCol(0.35 + 0.1 * pulse));   // glow
  eyeBuf.fillRoundRect(x, y, w, h, r, eyeCol(0.85 + 0.15 * pulse));
  if (h > 10) for (int sy = y + 3; sy < y + h - 2; sy += 4) eyeBuf.drawFastHLine(x + 3, sy, w - 6, eyeCol(0.6));
  int shY = y + (int)fmod(T * 40, h + 20) - 10;                                         // shimmer
  if (h > 16 && shY > y + 2 && shY < y + h - 3) eyeBuf.fillRect(x + 4, shY, w - 8, 2, LIGHT);
  if (shut > 0.01) {                                                                     // eyelid
    eyeBuf.fillRect(0, 0, EW, y - 4 + (int)(shut * (h + 10)), BLACK);
    if (shut > 0.85) eyeBuf.fillRoundRect(x, cy + h / 2 - 4, w, 4, 2, eyeCol(0.8));
  }
}

void drawEye(int side) {
  eyeBuf.fillScreen(BLACK);
  int cx = EW / 2, cy = EH / 2;
  eR = COL[theme][0]; eG = COL[theme][1]; eB = COL[theme][2];
  if (mood == LOVE) {                                                // beating hearts
    int s = 15 + (((int)(T * 4)) % 4 == 0 ? 2 : 0), hy = cy - 6 + (int)(3 * sin(T * 6));
    eyeBuf.fillCircle(cx - s * 3 / 4, hy, s, PINK); eyeBuf.fillCircle(cx + s * 3 / 4, hy, s, PINK);
    eyeBuf.fillTriangle(cx - s * 17 / 10, hy + s / 3, cx + s * 17 / 10, hy + s / 3, cx, hy + 2 * s + 4, PINK);
    eyeBuf.fillCircle(cx - s, hy - s / 3, 3, WHITE);
    return;
  }
  if (mood == DIZZY) {                                               // spinning spiral
    float rot = T * 6 * (side ? -1 : 1);
    for (float a = 0; a < 4 * PI; a += 0.22) eyeBuf.fillCircle(cx + 2.6 * a * cos(a + rot), cy + 2.6 * a * sin(a + rot), 3, MAIN);
    return;
  }
  float tw = 56, th = 64, toy = 0, shut = 0;
  int ox = 0, oy = 0, jit = 0, bob = 0;
  switch (mood) {
    case NORMAL:    ox = lookX; oy = lookY; shut = blink; break;
    case HAPPY:     tw = 64; th = 22; ox = lookX; bob = 5 * sin(T * 10); break;
    case SURPRISED: tw = 66; th = 78; break;
    case SCARED:    tw = 44; th = 54; jit = ((int)(T * 30)) % 2 ? 2 : -2; eR = SCARE[theme][0]; eG = SCARE[theme][1]; eB = SCARE[theme][2]; break;
    case SLEEPY:    tw = 58; shut = 0.55 + 0.1 * sin(T * 1.5); break;
    case BORED:     tw = 60; ox = lookX / 2; shut = 0.45 + 0.55 * blink; eR = eR * 7 / 10; eG = eG * 7 / 10; eB = eB * 7 / 10; break;
    case CONFUSED:  ox = lookX / 2; shut = blink; if (side) { th = 22; toy = -14; } break;
    case HIDING:    th = 4; break;
    case LISTENING: tw = 60; th = 66 + voiceLevel * 2; ox = lookX; oy = lookY - voiceLevel; shut = blink / 2; break;
    default: break;
  }
  curW[side] += (tw - curW[side]) * 0.35; curH[side] += (th - curH[side]) * 0.35; curOY[side] += (toy - curOY[side]) * 0.35;
  roundEye(cx + ox + jit, cy + oy + (int)curOY[side] + bob, curW[side], imax(4, curH[side]), shut);
}

// little extras above the right eye: z / ? (only redrawn when they change)
int lastAcc = -1;
void drawExtras() {
  int acc = mood == SLEEPY ? 1 + ((int)(T / 0.7)) % 2 : mood == CONFUSED ? 3 + ((int)(T / 0.4)) % 2 : 0;
  if (acc == lastAcc) return;
  lastAcc = acc;
  tft.fillRect(140, 20, 60, 44, BLACK);
  tft.setTextColor(MAIN);
  if (acc == 1) { tft.setTextSize(2); tft.setCursor(150, 44); tft.print("z"); tft.setTextSize(3); tft.setCursor(170, 22); tft.print("Z"); }
  if (acc == 3) { tft.setTextSize(4); tft.setCursor(158, 24); tft.print("?"); }
}

// chat replies typed out as small subtitles under the eyes
char say[84], subL[3][26];
int subN = 0, subTotal = 0, subDrawn = 0;
unsigned long subStart = 0, subUntil = 0;

void startSubtitle() {
  subN = subTotal = 0;
  int len = strlen(say), i = 0;
  while (i < len && subN < 3) {                                     // word wrap, 25 letters per line
    while (i < len && say[i] == ' ') i++;
    int end = imin(i + 25, len);
    if (end < len) { int sp = end; while (sp > i && say[sp] != ' ') sp--; if (sp > i) end = sp; }
    int k = imin(end - i, 25);
    memcpy(subL[subN], say + i, k); subL[subN][k] = 0; subTotal += k; subN++; i = end;
  }
  subDrawn = 0; subStart = millis(); subUntil = subStart + subTotal * 40UL + 4000;
  tft.fillRect(0, 172, 240, 40, BLACK);
}

void drawSubtitle() {
  if (!subN) return;
  if (millis() > subUntil) { tft.fillRect(0, 172, 240, 40, BLACK); subN = 0; return; }
  int want = imin(subTotal, (millis() - subStart) / 40), n = 0;     // 25 letters per second
  tft.setTextSize(1); tft.setTextColor(LIGHT, BLACK);
  for (int l = 0; l < subN; l++) {
    int len = strlen(subL[l]);
    for (int c = 0; c < len; c++, n++) {
      if (n < subDrawn) continue;
      if (n >= want) { subDrawn = want; return; }
      tft.setCursor(120 - len * 3 + c * 6, 174 + l * 12); tft.print(subL[l][c]);
    }
  }
  subDrawn = want;
}

void renderEyes() {
  unsigned long now = millis();
  T = now / 1000.0;
  mood = pickMood();
  if (mood != lastMood) {
    if (mood == SLEEPY)   sweep(900, 300, -40);
    if (mood == SCARED)   { beep(300, 60); beep(250, 60); beep(200, 120); }
    if (mood == CONFUSED) { beep(900, 60); beep(1300, 90); }
    if (mood == HIDING || mood == BORED) { beep(500, 80); beep(380, 140); }
    lastMood = mood;
  }
  static unsigned long nextGlance = 3000, glanceEnd = 0, nextBlink = 2000, blinkAt = 0;
  static float gx, gy;
  static bool dbl;
  if (now >= nextGlance) {                                          // glance every 5-10 s
    gx = random(2) ? 9 : -9; gy = random(-4, 3);
    glanceEnd = now + random(700, 1500); nextGlance = now + random(5000, 10000);
  }
  float tx = now < glanceEnd ? gx : 0, ty = now < glanceEnd ? gy : 0;
  if (now - potAt < 5000) { tx = map(potVal, 0, 1023, -10, 10); ty = 0; }
  if (now - phoneLookAt < 1500) { tx = phoneLX; ty = phoneLY; }
  lookX += (tx - lookX) * 0.3; lookY += (ty - lookY) * 0.3;
  if (now >= nextBlink) { blinkAt = now; dbl = random(100) < 15; nextBlink = now + random(2000, 6000); }   // blink 2-6 s
  unsigned long b = now - blinkAt;
  blink = b < 250 ? sin(b / 250.0 * PI) : (dbl && b >= 330 && b < 580) ? sin((b - 330) / 250.0 * PI) : 0;
  pulse = 0.5 + 0.5 * sin(T * 2.5);
  for (int s = 0; s < 2; s++) { drawEye(s); tft.drawRGBBitmap(EYE_X[s] - EW / 2, EYE_Y - EH / 2, eyeBuf.getBuffer(), EW, EH); }
  drawExtras();
  drawSubtitle();
}

// ---------------- info screens ----------------
Mode mode = M_EYES;
unsigned long infoUntil = 0;
int lastShown = -1;
char msg[16];
const char *MON[12] = {"JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"};

void text(const char *s, int y, int size, uint16_t c) {
  tft.setTextSize(size); tft.setTextColor(c, BLACK);
  tft.setCursor(120 - (int)strlen(s) * 3 * size, y); tft.print(s);
}
void toEyes() { mode = M_EYES; tft.fillScreen(BLACK); lastAcc = -1; subDrawn = 0; }
void show(Mode m, unsigned long ms) { mode = m; infoUntil = millis() + ms; lastShown = -1; tft.fillScreen(BLACK); }

void drawInfo() {
  RTCTime t; RTC.getTime(t);
  int h = t.getHour(), m = t.getMinutes(), s = t.getSeconds();
  char b[16];
  int key = mode == M_TIME ? h * 60 + m : mode == M_TEMP ? (int)(tempC + 0.5) : mode == M_BINARY ? s : 0;
  if (key == lastShown) return;
  lastShown = key;
  tft.fillRect(0, 60, 240, 120, BLACK);
  if (mode == M_TIME)  { sprintf(b, "%d:%02d", h % 12 ? h % 12 : 12, m); text(b, 85, 5, MAIN); text(h < 12 ? "AM" : "PM", 140, 2, DIM); }
  if (mode == M_DATE)  { sprintf(b, "%d %s", t.getDayOfMonth(), MON[Month2int(t.getMonth()) - 1]); text(b, 90, 4, MAIN);
                       sprintf(b, "%d", t.getYear()); text(b, 140, 2, DIM); }
  if (mode == M_TEMP)  { sprintf(b, "%d C", key); text(b, 90, 6, MAIN); }
  if (mode == M_MSG)   text(msg, 108, 3, MAIN);
  if (mode == M_BINARY) {
    int d[6] = {h / 10, h % 10, m / 10, m % 10, s / 10, s % 10};
    for (int i = 0; i < 6; i++) for (int bit = 0; bit < 4; bit++) {
      bool lit = d[i] & (1 << bit);
      tft.fillCircle(50 + i * 28, 168 - bit * 30, 10, lit ? MAIN : BLACK);
      tft.drawCircle(50 + i * 28, 168 - bit * 30, 10, lit ? MAIN : DIM);
    }
  }
}
void flashMsg(const char *s, unsigned long ms) { strncpy(msg, s, 15); msg[15] = 0; show(M_MSG, ms); }

// ---------------- pictures from the phone ----------------
// I<w>,<h>,<fmt>,<scale>,<clear> starts one (fmt 0 = 16-bit, 1 = 8-bit colour), the pixel bytes
// follow on imgCh, K closes it. Bytes wait in a ring buffer and are drawn in loop().
const int RING = 512;
uint8_t ring[RING];
volatile int rHead = 0, rTail = 0;
volatile bool picOpen = false;        // true only between a picture's start and its last row
int imW, imH, imFmt, imSc, imX, imY, imRow, imFill;

void picStart(const char *c) {
  int w = 0, h = 0, f = 0, sc = 2, clr = 1;
  sscanf(c + 1, "%d,%d,%d,%d,%d", &w, &h, &f, &sc, &clr);
  if (w < 1 || h < 1 || sc < 1 || w * sc > 240 || h * sc > 240 || w * (f ? 1 : 2) > 240) { picOpen = false; return; }
  imW = w; imH = h; imFmt = f; imSc = sc; imX = (240 - w * sc) / 2; imY = (240 - h * sc) / 2; imRow = imFill = 0;
  if (mode != M_PIC || clr) tft.fillScreen(BLACK);
  mode = M_PIC; infoUntil = millis() + 60000;
}

void picDrain() {                               // draw up to 4 finished rows per loop
  uint8_t  *row = (uint8_t *)eyeBuf.getBuffer();          // borrows the eye buffer (eyes are hidden)
  uint16_t *line = eyeBuf.getBuffer() + 256;
  int rowBytes = imW * (imFmt ? 1 : 2);
  for (int done = 0; done < 4 && rTail != rHead && imRow < imH; ) {
    row[imFill++] = ring[rTail]; rTail = (rTail + 1) % RING;
    if (imFill < rowBytes) continue;
    for (int x = 0; x < imW; x++) {
      uint16_t c;
      if (!imFmt) c = (row[2 * x] << 8) | row[2 * x + 1];
      else { uint8_t v = row[x]; c = ((v >> 5) * 31 / 7) << 11 | (((v >> 2) & 7) * 63 / 7) << 5 | (v & 3) * 31 / 3; }
      for (int k = 0; k < imSc; k++) line[x * imSc + k] = c;
    }
    for (int k = 0; k < imSc; k++) tft.drawRGBBitmap(imX, imY + imRow * imSc + k, line, imW * imSc, 1);
    imFill = 0; imRow++; done++; infoUntil = millis() + 60000;
    if (imRow >= imH) { picOpen = false; rHead = rTail = 0; }      // finished: ready for the next one
  }
}

// ---------------- phone commands ----------------
// T<sec> clock  M<n> mood  C<n> colour  L<x>,<y> look  S shake  N noise  P pet  Q1/Q0 mute
// V<0-9> your voice  F1/F0 face seen  X/W<text>/Y chat subtitle  I.../K picture  D0/D1 time/date
const int QN = 10;
char q[QN][21];
volatile int qHead = 0, qTail = 0;
volatile bool joined = false, phoneLeft = false;
bool bleOk = false;
unsigned long talkStart = 0, lastFace = 0, lastGreet = 0;

// callbacks run inside BLE.poll(): they only copy data, nothing else
void onCmd(BLEDevice, BLECharacteristic ch) {
  int nx = (qHead + 1) % QN;
  if (nx == qTail) return;
  int n = imin(ch.valueLength(), 20);
  memcpy(q[qHead], ch.value(), n); q[qHead][n] = 0; qHead = nx;
  if (n && (ch.value()[0] == 'I' || ch.value()[0] == 'K')) {   // new picture or stop: drop old bytes now
    rHead = rTail = 0; picOpen = ch.value()[0] == 'I';
  }
}
void onImg(BLEDevice, BLECharacteristic ch) {
  if (!picOpen) return;                                // stray bytes after a picture: ignore
  const uint8_t *v = ch.value();
  for (int i = 0; i < ch.valueLength(); i++) {
    int nx = (rHead + 1) % RING;
    if (nx == rTail) break;                      // full: drop (the phone waits per piece, so rare)
    ring[rHead] = v[i]; rHead = nx;
  }
}
void onJoin(BLEDevice) { joined = true; }
void onLeave(BLEDevice) { phoneLeft = true; }

void handle(const char *c) {
  unsigned long now = millis();
  int v = atoi(c + 1);
  const Mood PICK[7] = {NORMAL, HAPPY, LOVE, SURPRISED, DIZZY, SLEEPY, CONFUSED};
  switch (c[0]) {
    case 'T': { unsigned long e = strtoul(c + 1, 0, 10); if (e > 1700000000UL) { RTCTime t((time_t)e); RTC.setTime(t); } break; }
    case 'M':
      if (mode != M_EYES && mode != M_PIC) toEyes();
      interact();
      for (int m = 0; m < NMOODS; m++) until[m] = 0;
      if (v > 0 && v < 7) hold(PICK[v], v == 1 ? 5000 : v == 5 ? 6000 : v == 6 ? 4000 : 3000);
      else { cycleMood = NORMAL; cycleUntil = now + random(4000, 7000); }
      if (v == 1) chirp();
      if (v == 2) loveSnd();
      if (v == 3) gasp();
      if (v == 4) sweep(400, 1600, 100);
      break;
    case 'C': if (v >= 0 && v < 5 && v != theme) { setTheme(v); saveAt = now + 3000; if (mode == M_EYES) flashMsg(THEME[v], 1000); } break;
    case 'L': { const char *k = strchr(c, ','); phoneLX = constrain(v, -10, 10); phoneLY = k ? constrain(atoi(k + 1), -6, 6) : 0;
                if (now - phoneLookAt > 3000) interact(); phoneLookAt = now; break; }
    case 'S': if (!on(DIZZY)) { interact(); hold(DIZZY, 2500); sweep(400, 1600, 100); } break;
    case 'N': if (ready(cdNoise)) { interact(); hold(SURPRISED, 2500); gasp(); } break;
    case 'P': if (mode != M_EYES && mode != M_PIC) { toEyes(); }
              interact(); hold(HAPPY, 3000); chirp(); break;
    case 'Q': muted = v == 1; noTone(BUZ); if (!muted) beep(1500, 60); break;
    case 'V':
      if (v > 0) { if (!on(LISTENING)) { talkStart = now; interact(); } voiceLevel = imin(v, 9); hold(LISTENING, 700); }
      else if (on(LISTENING)) { until[LISTENING] = 0; voiceLevel = 0; if (now - talkStart > 1500) { hold(HAPPY, 1500); chirp(); } }
      break;
    case 'F':
      if (v == 1 && now - lastFace > 20000 && now - lastGreet > 30000) { lastGreet = now; interact(); hold(HAPPY, 2500); chirp(); }
      if (v == 1) lastFace = now;
      if (now - lastInteract > 5000) interact();
      break;
    case 'X': say[0] = 0; break;
    case 'W': strncat(say, c + 1, sizeof(say) - 1 - strlen(say)); break;
    case 'Y': if (say[0]) { interact(); if (mode != M_EYES) toEyes(); startSubtitle(); beep(1500, 30); } break;
    case 'I': picStart(c); break;
    case 'K': if (mode == M_PIC) toEyes(); break;
    case 'D': show(v ? M_DATE : M_TIME, 4000); break;
  }
}

void sendStatus() {
  RTCTime t; RTC.getTime(t);
  char s[32];
  snprintf(s, sizeof(s), "%d,%d,%d,%d,%d", (int)mood, theme, (int)(tempC * 10), muted, t.getHour() * 60 + t.getMinutes());
  statCh.writeValue(s);
}

void setUploadTime() {                          // the clock starts at the PC's time from the upload
  const char *mons = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char m[4] = {0}; int d = 1, y = 2026, hh = 12, mm = 0, ss = 0;
  sscanf(__DATE__, "%3s %d %d", m, &d, &y); sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);
  const char *p = strstr(mons, m);
  RTCTime t(d, static_cast<Month>(p ? (p - mons) / 3 : 0), y, hh, mm, ss, DayOfWeek::MONDAY, SaveLight::SAVING_TIME_INACTIVE);
  RTC.setTime(t);
}

// ---------------- setup + loop ----------------
void setup() {
  Serial.begin(115200);
  for (int i = 0; i < 4; i++) pinMode(SW[i], INPUT);
  pinMode(BUZ, OUTPUT);
  pinMode(TSOP, INPUT_PULLUP);
  delay(100);
  for (int i = 0; i < 4; i++) btnIdle[i] = digitalRead(SW[i]);
  attachInterrupt(digitalPinToInterrupt(TSOP), irISR, FALLING);

  tft.begin(SPI_HZ);
  BLACK = 0; WHITE = 0xFFFF; PINK = tft.color565(255, 90, 150);
  int saved = EEPROM.read(0);
  setTheme(saved < 5 ? saved : 0);
  tft.fillScreen(BLACK);
  text("hello!", 110, 3, MAIN);
  randomSeed(analogRead(POT) * 31 + analogRead(LDR) + micros());
  RTC.begin();
  setUploadTime();
  chirp();

  text("bluetooth...", 150, 1, DIM);
  if (BLE.begin()) {
    BLE.setLocalName("DeskMascot"); BLE.setDeviceName("DeskMascot");
    BLE.setAdvertisedService(svc);
    svc.addCharacteristic(cmdCh); svc.addCharacteristic(statCh); svc.addCharacteristic(imgCh);
    BLE.addService(svc);
    BLE.setEventHandler(BLEConnected, onJoin); BLE.setEventHandler(BLEDisconnected, onLeave);
    cmdCh.setEventHandler(BLEWritten, onCmd); imgCh.setEventHandler(BLEWritten, onImg);
    BLE.advertise();
    bleOk = true;
  } else { text("no bluetooth - unplug USB 10 s", 150, 1, DIM); delay(2000); }

  light = base = slow = readLight();
  delay(50);
  float t0 = 0; for (int i = 0; i < 4; i++) t0 += readTemp() / 4;
  tempOff = TEMP_NOW - t0; tempC = TEMP_NOW;
  lastInteract = millis();
  irFlag = false;
  toEyes();
}

void loop() {
  pollButtons();
  readSensors();
  unsigned long now = millis();

  if (bleOk) {
    BLE.poll();
    while (qTail != qHead) { char c[21]; memcpy(c, q[qTail], 21); qTail = (qTail + 1) % QN; handle(c); }
    if (joined) { joined = false; interact(); hold(HAPPY, 3000); chirp(); flashMsg("PHONE", 1200); }
    if (phoneLeft) { phoneLeft = false; beep(900, 60); beep(600, 90); BLE.advertise(); }
    static unsigned long st = 0;
    bool conn = BLE.connected();
    if (conn && !picOpen && now - st > 1000) { st = now; sendStatus(); }   // quiet while a picture arrives
    if (saveAt && now > saveAt && !conn) { saveAt = 0; if (EEPROM.read(0) != theme) EEPROM.write(0, theme); }
  }
  if (mode == M_PIC) picDrain();

  if (irFlag) { irFlag = false; if (ready(cdIR)) { interact(); hold(SURPRISED, 2500); gasp(); } }

  // buttons
  if (shortP == 0) { if (mode == M_TIME) show(M_BINARY, 0); else if (mode == M_BINARY) toEyes(); else show(M_TIME, 4000); }
  if (shortP == 1) show(M_DATE, 3000);
  if (shortP == 2) show(M_TEMP, 3000);
  if (shortP == 3) {                              // 1 press happy, 3 quick presses love
    static unsigned long lastPet = 0; static int pets = 0;
    if (mode != M_EYES) toEyes();
    pets = now - lastPet < 1500 ? pets + 1 : 1; lastPet = now;
    if (pets >= 3) { pets = 0; hold(LOVE, 3000); until[HAPPY] = 0; loveSnd(); } else { hold(HAPPY, 3000); chirp(); }
  }
  if (longP == 1) { setTheme((theme + 1) % 5); saveAt = now + 3000; flashMsg(THEME[theme], 1200); beep(1400, 40); }
  if (longP == 2) { muted = !muted; noTone(BUZ); if (!muted) beep(1500, 60); flashMsg(muted ? "MUTE" : "SOUND ON", 1500); }
  if (longP == 3) { if (mode != M_EYES) toEyes(); hold(SURPRISED, 2500); gasp(); }

  if (mode != M_EYES && mode != M_BINARY && now > infoUntil) toEyes();

  static unsigned long nextFrame = 0;
  if (mode == M_EYES) { if (now >= nextFrame) { nextFrame = now + 42; renderEyes(); } }   // 24 fps
  else if (mode != M_PIC) drawInfo();
}
