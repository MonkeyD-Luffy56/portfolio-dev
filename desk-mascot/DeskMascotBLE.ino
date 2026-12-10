/*
  DESK MASCOT  -  round-screen + iPhone (Bluetooth) edition
  Arduino UNO R4 WiFi + GC9A01 1.28" round TFT + Digital & Analog IO board

  WHAT IT DOES
    Robot eyes at 24 fps that blink at random (sometimes twice) and glance around.
    Moods: normal / happy / confused (random picks), love, surprised, scared,
    eyes-closed (hiding), sleepy, bored, dizzy, + optional hot / cold.
    Colours: amber, blue, coral, lilac, light green (remembered after power-off).

  PHONE  (Bluetooth, no Wi-Fi needed)
    Open the DeskMascot remote page in the Bluefy browser on the iPhone, tap Connect.
    The phone sets the clock, and can: tilt -> eyes follow, shake -> dizzy,
    loud clap -> surprised, pick a mood, change the colour, mute, pet it.
    Camera: eyes follow your face, it says hello when you come back. Voice: while you talk
    its eyes widen and bob with your voice, and it chirps back when you stop.
    The screen shows "PHONE" when it connects. It still works on its own without the phone.

  BUTTONS
    SW1  press        : show the time   (press again while it shows -> binary clock, again -> eyes)
    SW1  hold 3 s     : set the time    (SW1 next / done, SW2 +, SW3 -)
    SW2  press        : show the date
    SW2  hold 1 s     : next eye colour  (amber -> blue -> coral -> lilac -> light green)
    SW3  press        : show the temperature
    SW3  hold 1 s     : silent mode on / off
    SW4  press        : pet it  (1 press = happy, 3 quick presses = heart eyes)
    SW4  hold 1 s     : surprise it

  MOOD TIMING  (all tweakable under YOUR SETTINGS)
    normal 20-60 s (60 %), happy 8-15 s (30 %), confused 3-5 s (10 %) - random every time
    after surprised / love / dizzy / peeking : back to normal for 4-7 s, then the cycle resumes
    same trigger again within 10 s          : ignored (no spam from a flickering light or remote)

  AUTOMATIC
    11 pm             : a yawn every few minutes
    00:00 - 06:00     : short naps (5-8 s) with 40-90 s awake in between - always silent
                        a button or the room lighting up wakes it with a quick surprised look
    fully dark room   : scared for 3 s, then eyes closed until the light comes back,
                        then a 2 s confused peek and back to normal   (at night: straight to closed)
    nobody around 5 min : bored, half-closed eyes - any interaction makes it happy again
    wave over the LDR : happy chirp          fast flicker over LDR : dizzy
    TV remote button  : surprised            knob (POT) : eyes look left / right

  CLOCK
    No Wi-Fi in this version: the clock starts at your PC's time when you upload,
    and the phone corrects it every time it connects.

  WIRING
    Screen : SCL->D13  SDA->D11  CS->D10  DC->D9  RST->D8  VCC->3.3V  GND->GND   (leave D12 empty)
    Green board : 5V->5V  GND->GND  TSOP->D2  SW1->D3  SW2->D4  SW3->D5  SW4->D6
                  BUZZER->D7  POT->A0  LDR->A1  LM35->A2   (LEDs and relay not connected)

  LIBRARIES : Adafruit GC9A01A + Adafruit GFX + ArduinoBLE  (Library Manager)

  FIRST TIME
    Serial Monitor (115200): cover the LDR. If "light" goes UP, set LDR_INVERT = true.
*/

#include <ArduinoBLE.h>
#include "RTC.h"
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include <EEPROM.h>

// ======================= YOUR SETTINGS =======================

const uint32_t SPI_HZ  = 8000000;  // 16000000 if your wires allow, 4000000 if you see garbage
const bool  LDR_INVERT = false;    // true if covering the LDR makes the number go UP
const float TEMP_ROOM_NOW = 23.0;  // room temp at power-on (calibrates the LM35). 0 = off
const bool  USE_12H       = true;
const bool  REACT_TO_ROOM = false; // true = hot / cold faces from the LM35
const float HOT_C = 32.0, COLD_C = 18.0;

// mood timing (milliseconds)
const unsigned long NORMAL_MIN = 20000,  NORMAL_MAX = 60000;
const unsigned long HAPPY_MIN  = 8000,   HAPPY_MAX  = 15000;
const unsigned long CONF_MIN   = 3000,   CONF_MAX   = 5000;
const int  PCT_NORMAL = 60, PCT_HAPPY = 30;              // the rest (10 %) is confused
const unsigned long SETTLE_MIN = 4000,   SETTLE_MAX = 7000;   // calm "normal" after a reaction
const unsigned long NAP_MIN    = 5000,   NAP_MAX    = 8000;   // night naps (short!)
const unsigned long AWAKE_MIN  = 40000,  AWAKE_MAX  = 90000;  // awake time between naps
const unsigned long SCARED_MS  = 3000;
const unsigned long PEEK_MS    = 2000;
const unsigned long BORED_AFTER = 300000;                // 5 min with nobody around
const unsigned long COOLDOWN   = 10000;                  // same trigger ignored for 10 s
// =============================================================

// ---------- pins ----------
const int TSOP_PIN = 2;
const int SW[4]    = {3, 4, 5, 6};
const int BUZZER   = 7;
const int POT = A0, LDR = A1, LM35 = A2;
#define TFT_CS  10
#define TFT_DC  9
#define TFT_RST 8

enum Mood { NORMAL, HAPPY, LOVE, SLEEPY, HOT, COLD, SURPRISED, DIZZY, CONFUSED, SCARED, HIDING, BORED, LISTENING };
enum Mode { M_EYES, M_TIME, M_DATE, M_TEMP, M_MSG, M_BINARY, M_SET, M_SAY, M_IMG };

Adafruit_GC9A01A tft(TFT_CS, TFT_DC, TFT_RST);
// Bluetooth: one service, a command characteristic (phone -> mascot)
// and a status characteristic (mascot -> phone)
BLEService        mascotSvc("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0001");
BLECharacteristic cmdChar  ("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0002", BLEWrite | BLEWriteWithoutResponse, 20);
BLECharacteristic statChar ("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0003", BLERead | BLENotify, 32);
BLECharacteristic imgChar  ("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0004", BLEWrite | BLEWriteWithoutResponse, 180);  // picture bytes
bool bleOk = false;
volatile bool phoneJustConnected = false, phoneJustLeft = false;

const int EW = 80, EH = 96;          // one eye is drawn off-screen in this buffer
GFXcanvas16 eyeBuf(EW, EH);
const int EYE_X[2] = {75, 165}, EYE_Y = 115;   // eye centres on the screen

uint16_t BLACK, WHITE, MAIN, DIM, PINK, LIGHT;   // MAIN = the current eye colour

int imin(int a, int b) { return a < b ? a : b; }
int imax(int a, int b) { return a > b ? a : b; }
float smooth01(float x) { if (x < 0) x = 0; if (x > 1) x = 1; return x * x * (3 - 2 * x); }

// =============================================================
//  COLOUR THEMES  (SW2 hold)  -  scared uses a contrasting pale colour
// =============================================================
const int NUM_THEMES = 5;
const char *THEME_NAME[NUM_THEMES] = {"AMBER", "BLUE", "CORAL", "LILAC", "GREEN"};
const uint8_t THEME_RGB[NUM_THEMES][3]  = {{255,165, 30}, { 60,170,255}, {255,110, 90}, {200,150,255}, {120,240,140}};
const uint8_t SCARED_RGB[NUM_THEMES][3] = {{170,210,255}, {255,240,150}, {160,240,255}, {180,255,210}, {225,190,255}};
const uint8_t COLD_RGB[NUM_THEMES][3]   = {{150,200,255}, {220,240,255}, {150,200,255}, {150,200,255}, {150,200,255}};
int theme = 0;
uint8_t themeR, themeG, themeB;

void applyTheme() {
  themeR = THEME_RGB[theme][0]; themeG = THEME_RGB[theme][1]; themeB = THEME_RGB[theme][2];
  MAIN  = tft.color565(themeR, themeG, themeB);
  DIM   = tft.color565(themeR * 43 / 100, themeG * 43 / 100, themeB * 43 / 100);
  LIGHT = tft.color565((themeR + 255 * 2) / 3, (themeG + 255 * 2) / 3, (themeB + 255 * 2) / 3);
}

// Writing the R4's EEPROM (really flash) blocks the chip for a moment. Doing that while the
// phone is connected breaks the Bluetooth link and freezes the board, so the colour is only
// saved 3 s after the last change AND while no phone is connected.
unsigned long themeSaveAt = 0;
void saveThemeIfIdle(bool phoneConnected) {
  if (themeSaveAt == 0 || millis() < themeSaveAt || phoneConnected) return;
  themeSaveAt = 0;
  if (EEPROM.read(0) != theme) EEPROM.write(0, theme);
}

void nextTheme() {
  theme = (theme + 1) % NUM_THEMES;
  themeSaveAt = millis() + 3000;          // saved later, see saveThemeIfIdle()
  applyTheme();
}

// =============================================================
//  SOUND  (silent mode + night = quiet)
// =============================================================
bool silentMode = false;
bool isNight() { RTCTime t; RTC.getTime(t); return t.getHour() < 6; }
bool quiet()   { return silentMode || isNight(); }

void beep(int fr, int ms) { if (quiet()) return; tone(BUZZER, fr, ms); delay(ms); noTone(BUZZER); }
void chirp()   { beep(1800, 40); beep(2400, 60); }
void yawn()    { if (quiet()) return; for (int f = 900; f > 300; f -= 40) { tone(BUZZER, f, 20); delay(20); } noTone(BUZZER); }
void ouch()    { beep(600, 80); beep(400, 120); }
void loveSnd() { beep(1300, 70); beep(1700, 70); beep(2100, 120); }
void boing()   { if (quiet()) return; for (int f = 400; f < 1600; f += 100) { tone(BUZZER, f, 15); delay(15); } noTone(BUZZER); }
void sighSnd() { beep(600, 100); beep(420, 200); }

void interact();   // in the MOODS section: wakes it up / cheers it up

// =============================================================
//  BUTTONS  (short press + long press)
// =============================================================
int idleLevel[4];
bool btnDown[4], longFired[4];
unsigned long btnT[4];
int shortPress = -1, longPress = -1;
unsigned long lastInteract = 0;

void pollButtons() {
  shortPress = longPress = -1;
  unsigned long now = millis();
  for (int i = 0; i < 4; i++) {
    bool p = digitalRead(SW[i]) != idleLevel[i];
    if (p && !btnDown[i] && now - btnT[i] > 30) {
      btnDown[i] = true; btnT[i] = now; longFired[i] = false;
    } else if (p && btnDown[i] && !longFired[i] && now - btnT[i] > (i == 0 ? 3000UL : 1000UL)) {
      longFired[i] = true; longPress = i; interact();
    } else if (!p && btnDown[i] && now - btnT[i] > 30) {
      btnDown[i] = false;
      if (!longFired[i]) { shortPress = i; interact(); }
      btnT[i] = now;
    }
  }
}

// =============================================================
//  CLOCK  (upload time at boot, the phone corrects it)
// =============================================================
bool timeValid = false;

void setUploadTime() {                         // clock starts at the PC's time when compiled
  const char *mons = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char m[4] = {0};
  int d = 1, y = 2026, hh = 12, mm = 0, ss = 0;
  sscanf(__DATE__, "%3s %d %d", m, &d, &y);
  sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);
  const char *p = strstr(mons, m);
  int mo = p ? (p - mons) / 3 : 0;
  RTCTime t(d, static_cast<Month>(mo), y, hh, mm, ss, DayOfWeek::MONDAY, SaveLight::SAVING_TIME_INACTIVE);
  RTC.setTime(t);
}

// =============================================================
//  SENSORS
// =============================================================
float tempC = 25, tempOffset = 0, light = 500, lightBase = 500;
int potVal = 512, lastPotVal = 512;
unsigned long sensT = 0, potMovedAt = 0, darkSince = 0, darkAt = 0;
bool isDark = false, inShadow = false;
unsigned long shadowStart = 0, shadowTimes[4];
int shadowIdx = 0;
volatile bool irFlag = false;
void irISR() { irFlag = true; }

unsigned long happyUntil = 0, loveUntil = 0, surpriseUntil = 0, dizzyUntil = 0, peekUntil = 0;
unsigned long lastIR = 0, lastDizzy = 0, lastWave = 0, lastDarkEnd = 0, lastLightUp = 0;
bool skipScared = false;
unsigned long lastNoise = 0, phoneLookAt = 0;
float phoneLX = 0, phoneLY = 0;
unsigned long listenUntil = 0, talkStart = 0, lastGreet = 0, lastFaceSeen = 0;
int voiceLevel = 0;          // 1-9 while you talk to it
float lightSlow = 500;

// cooldown check: true if this trigger may fire now (and starts its 10 s cooldown)
bool ready(unsigned long &last) {
  unsigned long now = millis();
  if (last != 0 && now - last < COOLDOWN) return false;
  last = now;
  return true;
}

void readSensors() {
  if (millis() - sensT < 50) return;
  sensT = millis();
  unsigned long now = sensT;

  long s = 0;
  for (int i = 0; i < 8; i++) s += analogRead(LM35);
  tempC = tempC * 0.9 + ((s / 8.0) * 5000.0 / 1024.0 / 10.0 + tempOffset) * 0.1;

  int raw = analogRead(LDR);
  float l = LDR_INVERT ? 1023 - raw : raw;
  light = light * 0.6 + l * 0.4;
  if (light > lightBase) lightBase += (light - lightBase) * 0.05;
  else                   lightBase += (light - lightBase) * 0.00003;

  // room lights up suddenly -> counts as someone being around (wakes it from naps / boredom)
  if (light > lightSlow * 1.5 + 40 && ready(lastLightUp)) interact();
  lightSlow += (light - lightSlow) * 0.02;

  // fully dark for 2 s -> dark (stays until clearly brighter)
  if (!isDark) {
    if (light < lightBase * 0.25) { if (!darkSince) darkSince = now; } else darkSince = 0;
    if (darkSince && now - darkSince > 2000) {
      isDark = true; darkAt = now;
      // no scared face at night, or if it was dark again within 10 s
      skipScared = isNight() || (lastDarkEnd != 0 && now - lastDarkEnd < COOLDOWN);
    }
  } else if (light > lightBase * 0.45) {
    isDark = false; darkSince = 0; lastDarkEnd = now;
    peekUntil = now + PEEK_MS;                                  // peek out, confused, for 2 s
  }

  // shadows: quick wave = happy, fast flicker = dizzy   (each with a 10 s cooldown)
  bool shadow = light < lightBase * 0.7 && !isDark;
  if (shadow && !inShadow) {
    inShadow = true; shadowStart = now;
    shadowTimes[shadowIdx++ % 4] = now;
    int recent = 0;
    for (int i = 0; i < 4; i++) if (now - shadowTimes[i] < 1500) recent++;
    if (recent >= 3 && now > dizzyUntil && ready(lastDizzy)) {
      interact(); dizzyUntil = now + random(2000, 3000); boing();
    }
  } else if (!shadow && inShadow) {
    inShadow = false;
    if (now - shadowStart < 800 && now > dizzyUntil && ready(lastWave)) {
      interact(); happyUntil = now + 2500; chirp();
    }
  }

  potVal = analogRead(POT);
  if (abs(potVal - lastPotVal) > 30) { lastPotVal = potVal; potMovedAt = now; interact(); }
}

// =============================================================
//  MOODS
// =============================================================
Mood mood = NORMAL, lastMood = NORMAL, cycleMood = NORMAL;
unsigned long cycleUntil = 0;
bool napping = false;
unsigned long napUntil = 0, nextNap = 0, yawnUntil = 0, nextYawn = 0;
bool wasSpecial = false;

// back to plain normal for a few seconds, then the random cycle carries on
void settleToNormal() {
  cycleMood  = NORMAL;
  cycleUntil = millis() + random(SETTLE_MIN, SETTLE_MAX);
}

// any interaction: wakes it from a nap (quick surprised look), cheers it up when bored
void interact() {
  unsigned long now = millis();
  if (mood == SLEEPY) {
    napping = false; yawnUntil = 0;
    nextNap = now + random(AWAKE_MIN, AWAKE_MAX);
    surpriseUntil = now + 1200;
  } else if (mood == BORED) {
    happyUntil = now + 3000;
    chirp();
  }
  lastInteract = now;
}

Mood pickMood() {
  unsigned long now = millis();
  RTCTime t; RTC.getTime(t);
  int hour = t.getHour();

  // when a reaction / peek / happy burst ends -> normal for a few seconds
  bool special = now < loveUntil || now < surpriseUntil || now < dizzyUntil || now < listenUntil ||
                 now < peekUntil || now < happyUntil || now < yawnUntil || isDark || napping;
  if (wasSpecial && !special) settleToNormal();
  wasSpecial = special;

  if (now < loveUntil)     return LOVE;
  if (now < surpriseUntil) return SURPRISED;
  if (now < dizzyUntil)    return DIZZY;
  if (isDark) return (!skipScared && now - darkAt < SCARED_MS) ? SCARED : HIDING;
  if (now < peekUntil)     return CONFUSED;
  if (now < listenUntil)   return LISTENING;              // you are talking to it

  // night: short naps with long awake gaps
  if (hour < 6) {
    if (napping && now > napUntil) { napping = false; nextNap = now + random(AWAKE_MIN, AWAKE_MAX); }
    if (!napping && now >= nextNap) { napping = true; napUntil = now + random(NAP_MIN, NAP_MAX); }
    if (napping) return SLEEPY;
  } else napping = false;

  // 11 pm: a yawn every few minutes
  if (hour == 23 && now >= nextYawn) { yawnUntil = now + 3000; nextYawn = now + random(120000, 300000); }
  if (now < yawnUntil) return SLEEPY;

  if (REACT_TO_ROOM) {
    if (tempC > HOT_C)  return HOT;
    if (tempC < COLD_C) return COLD;
  }
  if (now < happyUntil) return HAPPY;
  if (now - lastInteract > BORED_AFTER) return BORED;

  if (now > cycleUntil) {                                     // weighted random pick
    int r = random(100);
    Mood next = r < PCT_NORMAL ? NORMAL : (r < PCT_NORMAL + PCT_HAPPY ? HAPPY : CONFUSED);
    if (cycleMood == CONFUSED && next == CONFUSED) next = NORMAL;
    cycleMood = next;
    cycleUntil = now + (next == NORMAL ? random(NORMAL_MIN, NORMAL_MAX)
                      : next == HAPPY  ? random(HAPPY_MIN, HAPPY_MAX)
                                       : random(CONF_MIN, CONF_MAX));
  }
  return cycleMood;
}

// =============================================================
//  EYE DRAWING
// =============================================================
float T = 0;                       // seconds since start
float lookX = 0, lookY = 0, blinkShut = 0, pulse = 0;
float curW[2] = {56, 56}, curH[2] = {64, 64}, curOY[2] = {0, 0};
uint8_t eyeR = 255, eyeG = 165, eyeB = 30;

uint16_t eyeCol(float k) {
  if (k > 1) k = 1;
  return tft.color565((int)(eyeR * k), (int)(eyeG * k), (int)(eyeB * k));
}

// the classic glowing rounded-square eye, with scanlines, shimmer and a top shutter
void roundEye(int cx, int cy, int w, int h, float shut) {
  int x = cx - w / 2, y = cy - h / 2;
  int r = imin(14, h / 2);
  eyeBuf.fillRoundRect(x - 4, y - 4, w + 8, h + 8, r + 4, eyeCol(0.35 + 0.1 * pulse));
  eyeBuf.fillRoundRect(x, y, w, h, r, eyeCol(0.85 + 0.15 * pulse));
  if (h > 10) {
    uint16_t scan = eyeCol(0.6);
    for (int sy = y + 3; sy < y + h - 2; sy += 4) eyeBuf.drawFastHLine(x + 3, sy, w - 6, scan);
  }
  if (h > 16) {
    int shY = y + (int)fmod(T * 40, h + 20) - 10;
    if (shY > y + 2 && shY < y + h - 3) eyeBuf.fillRect(x + 4, shY, w - 8, 2, LIGHT);
  }
  if (shut > 0.01) {
    int sh = (int)(shut * (h + 10));
    eyeBuf.fillRect(0, 0, EW, y - 4 + sh, BLACK);
    if (shut > 0.85) eyeBuf.fillRoundRect(x, cy + h / 2 - 4, w, 4, 2, eyeCol(0.8));
  }
}

void drawEye(int side) {
  eyeBuf.fillScreen(BLACK);
  int cx = EW / 2, cy = EH / 2;

  eyeR = themeR; eyeG = themeG; eyeB = themeB;                 // current theme colour
  if (mood == LOVE) {                                          // beating pink hearts
    int s = 15 + (((int)(T * 4)) % 4 == 0 ? 2 : 0);
    int hy = cy - 6 + (int)(3 * sin(T * 6));
    eyeBuf.fillCircle(cx - (s * 3) / 4, hy, s, PINK);
    eyeBuf.fillCircle(cx + (s * 3) / 4, hy, s, PINK);
    eyeBuf.fillTriangle(cx - (s * 17) / 10, hy + s / 3, cx + (s * 17) / 10, hy + s / 3, cx, hy + 2 * s + 4, PINK);
    eyeBuf.fillCircle(cx - s, hy - s / 3, 3, WHITE);
    return;
  }
  if (mood == DIZZY) {                                         // spinning spiral
    float rot = T * 6 * (side ? -1 : 1);
    for (float a = 0; a < 4 * PI; a += 0.22) {
      float rr = 2.6 * a;
      eyeBuf.fillCircle(cx + (int)(rr * cos(a + rot)), cy + (int)(rr * sin(a + rot)), 3, MAIN);
    }
    return;
  }

  // ---- rectangle eyes: target size per mood, then glide there ----
  float tw = 56, th = 64, toy = 0, shut = 0;
  int ox = 0, oy = 0, jitter = 0, bounce = 0;
  switch (mood) {
    case NORMAL:    ox = lookX; oy = lookY; shut = blinkShut; break;
    case HAPPY:     tw = 64; th = 22; ox = lookX; bounce = (int)(5 * sin(T * 10)); break;
    case SURPRISED: tw = 66; th = 78; break;
    case SCARED:    tw = 44; th = 54; jitter = ((int)(T * 30)) % 2 ? 2 : -2;
                    eyeR = SCARED_RGB[theme][0]; eyeG = SCARED_RGB[theme][1]; eyeB = SCARED_RGB[theme][2]; break;
    case SLEEPY:    tw = 58; shut = 0.55 + 0.1 * sin(T * 1.5); break;
    case BORED:     tw = 60; ox = lookX / 2; shut = 0.45 + 0.55 * blinkShut;
                    eyeR = eyeR * 7 / 10; eyeG = eyeG * 7 / 10; eyeB = eyeB * 7 / 10; break;   // a bit dimmer
    case CONFUSED:  ox = lookX / 2; shut = blinkShut;
                    if (side == 1) { th = 22; toy = -14; } break;
    case HOT:       th = 30; eyeR = 255; eyeG = 80; eyeB = 20; break;
    case COLD:      tw = 40; th = 44; jitter = ((int)(T * 20)) % 2 ? 1 : -1;
                    eyeR = COLD_RGB[theme][0]; eyeG = COLD_RGB[theme][1]; eyeB = COLD_RGB[theme][2]; break;
    case HIDING:    th = 4; break;
    case LISTENING: tw = 60; th = 66 + voiceLevel * 2;     // eyes widen and bob with your voice
                    ox = lookX; oy = lookY - voiceLevel; shut = blinkShut * 0.5; break;
    default: break;
  }
  curW[side]  += (tw  - curW[side])  * 0.35;
  curH[side]  += (th  - curH[side])  * 0.35;
  curOY[side] += (toy - curOY[side]) * 0.35;
  roundEye(cx + ox + jitter, cy + oy + (int)curOY[side] + bounce,
           (int)curW[side], imax(4, (int)curH[side]), shut);
}

// ---------- extras around the eyes (only redrawn when they change) ----------
int lastAcc = -1;

void drawExtras() {
  int acc = 0;
  if (mood == SLEEPY)   acc = 1 + ((int)(T / 0.7)) % 2;          // 1 = z shown, 2 = hidden
  if (mood == CONFUSED) acc = 3 + ((int)(T / 0.4)) % 2;          // 3 = ? shown, 4 = hidden
  if (mood == HOT)      acc = 5 + ((int)(T / 0.3)) % 3;          // 5..7 = sweat drop falling
  if (acc != lastAcc) {
    lastAcc = acc;
    tft.fillRect(140, 20, 60, 44, BLACK);
    tft.setTextColor(MAIN);
    if (acc == 1) { tft.setTextSize(2); tft.setCursor(150, 44); tft.print("z");
                    tft.setTextSize(3); tft.setCursor(170, 22); tft.print("Z"); }
    if (acc == 3) { tft.setTextSize(4); tft.setCursor(158, 24); tft.print("?"); }
    if (acc >= 5) { int dy = (acc - 5) * 8;
                    uint16_t c = tft.color565(90, 190, 255);
                    tft.fillCircle(186, 40 + dy, 6, c);
                    tft.fillTriangle(180, 38 + dy, 192, 38 + dy, 186, 26 + dy, c); }
  }
}

// =============================================================
//  SUBTITLES  -  chatbot replies typed out in small text under the eyes
// =============================================================
const int SUB_LINES = 3, SUB_CHARS = 25, SUB_Y = 174, SUB_CPS = 25;   // 25 letters per second
char subLine[SUB_LINES][SUB_CHARS + 1];
int subCount = 0, subTotal = 0, subDrawn = 0;
unsigned long subStart = 0, subUntil = 0;

void startSubtitle(const char *t) {
  subCount = 0; subTotal = 0;
  int len = strlen(t), i = 0;
  while (i < len && subCount < SUB_LINES) {                  // word wrap into 3 short lines
    while (i < len && t[i] == ' ') i++;
    int end = imin(i + SUB_CHARS, len);
    if (end < len) { int sp = end; while (sp > i && t[sp] != ' ') sp--; if (sp > i) end = sp; }
    int k = imin(end - i, SUB_CHARS);
    memcpy(subLine[subCount], t + i, k); subLine[subCount][k] = 0;
    subTotal += k; subCount++; i = end;
  }
  subDrawn = 0;
  subStart = millis();
  subUntil = subStart + (unsigned long)subTotal * 1000 / SUB_CPS + 4000;   // stays 4 s after typing
  tft.fillRect(0, SUB_Y - 2, 240, SUB_LINES * 12 + 4, BLACK);
}

// draws only the letters that are new since last frame (cheap), clears when time is up
void drawSubtitle() {
  if (subCount == 0) return;
  unsigned long now = millis();
  if (now > subUntil) { tft.fillRect(0, SUB_Y - 2, 240, SUB_LINES * 12 + 4, BLACK); subCount = 0; return; }
  int want = imin(subTotal, (int)((now - subStart) * SUB_CPS / 1000));
  tft.setTextSize(1);
  tft.setTextColor(LIGHT, BLACK);
  int n = 0;
  for (int l = 0; l < subCount; l++) {
    int len = strlen(subLine[l]), x0 = 120 - len * 3, y = SUB_Y + l * 12;
    for (int c = 0; c < len; c++, n++) {
      if (n < subDrawn) continue;
      if (n >= want) { subDrawn = want; return; }
      tft.setCursor(x0 + c * 6, y);
      tft.print(subLine[l][c]);
    }
  }
  subDrawn = want;
}

void renderEyes() {
  unsigned long now = millis();
  T = now / 1000.0;
  mood = pickMood();
  if (mood != lastMood) {                                      // little sounds on mood change
    if (mood == SLEEPY)   yawn();
    if (mood == HOT)      ouch();
    if (mood == SCARED)   { beep(300, 60); beep(250, 60); beep(200, 120); }
    if (mood == CONFUSED) { beep(900, 60); beep(1300, 90); }
    if (mood == HIDING)   { beep(500, 80); beep(380, 140); }
    if (mood == BORED)    sighSnd();
    lastMood = mood;
  }

  // glance every 5-10 s (holds ~1 s, then back to the centre); the knob takes over when turned
  static unsigned long nextGlance = 3000, glanceUntil = 0;
  static float gx = 0, gy = 0;
  if (now >= nextGlance) {
    const float GX[6] = {-9, 9, -7, 7, -9, 9}, GY[6] = {0, 0, -4, -4, 2, 2};
    int g = random(6);
    gx = GX[g]; gy = GY[g];
    glanceUntil = now + random(700, 1500);
    nextGlance  = now + random(5000, 10000);
  }
  float tx = now < glanceUntil ? gx : 0, ty = now < glanceUntil ? gy : 0;
  if (now - potMovedAt < 5000) { tx = map(potVal, 0, 1023, -10, 10); ty = 0; }
  if (now - phoneLookAt < 1500) { tx = phoneLX; ty = phoneLY; }      // phone tilt wins
  lookX += (tx - lookX) * 0.3;
  lookY += (ty - lookY) * 0.3;

  // blink every 2-6 s, sometimes a double blink
  static unsigned long nextBlink = 2000, blinkStart = 0;
  static bool doubleBlink = false;
  if (now >= nextBlink) {
    blinkStart  = now;
    doubleBlink = random(100) < 15;
    nextBlink   = now + random(2000, 6000);
  }
  unsigned long be = now - blinkStart;
  if (be < 250)                                blinkShut = sin(be / 250.0 * PI);
  else if (doubleBlink && be >= 330 && be < 580) blinkShut = sin((be - 330) / 250.0 * PI);
  else                                         blinkShut = 0;
  pulse = 0.5 + 0.5 * sin(T * 2.5);

  for (int side = 0; side < 2; side++) {
    drawEye(side);
    tft.drawRGBBitmap(EYE_X[side] - EW / 2, EYE_Y - EH / 2, eyeBuf.getBuffer(), EW, EH);
  }
  drawExtras();
  drawSubtitle();
}

// =============================================================
//  INFO SCREENS
// =============================================================
Mode mode = M_EYES;
unsigned long infoUntil = 0;
bool needDraw = true;
int lastShown = -1;
int setField = 0;
char msgText[16] = "";
char sayText[84] = "";        // chatbot reply, sent from the phone in pieces
const char *MONTHS[12] = {"JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"};

void centerText(const char *s, int y, int size, uint16_t c) {
  tft.setTextSize(size);
  tft.setTextColor(c, BLACK);
  tft.setCursor(120 - (int)strlen(s) * 6 * size / 2, y);
  tft.print(s);
}

void enterEyes() {
  mode = M_EYES;
  tft.fillScreen(BLACK);
  lastAcc = -1;
  subDrawn = 0;                     // screen was wiped: retype the subtitle from the start
}

void showInfo(Mode m, unsigned long ms) {
  mode = m; infoUntil = millis() + ms; needDraw = true; lastShown = -1;
  tft.fillScreen(BLACK);
}

void drawTimeScreen() {
  RTCTime t; RTC.getTime(t);
  int key = t.getHour() * 60 + t.getMinutes();
  if (key == lastShown) return;
  lastShown = key;
  int h = t.getHour();
  const char *ampm = h < 12 ? "AM" : "PM";
  if (USE_12H) { h %= 12; if (h == 0) h = 12; }
  char buf[8];
  sprintf(buf, USE_12H ? "%d:%02d" : "%02d:%02d", h, t.getMinutes());
  tft.fillRect(0, 70, 240, 100, BLACK);
  centerText(buf, 85, 5, MAIN);
  if (USE_12H) centerText(ampm, 140, 2, DIM);
}

void drawDateScreen() {
  if (!needDraw) return;
  needDraw = false;
  RTCTime t; RTC.getTime(t);
  char buf[12];
  sprintf(buf, "%d %s", t.getDayOfMonth(), MONTHS[(Month2int(t.getMonth()) + 11) % 12]);
  centerText(buf, 90, 4, MAIN);
  sprintf(buf, "%d", t.getYear());
  centerText(buf, 140, 2, DIM);
}

void drawTempScreen() {
  int v = (int)(tempC + 0.5);
  if (v == lastShown) return;
  lastShown = v;
  char buf[8];
  sprintf(buf, "%d", v);
  tft.fillRect(0, 70, 240, 100, BLACK);
  int size = 7, w = strlen(buf) * 6 * size;
  int x = 120 - (w + 40) / 2;
  tft.setTextSize(size); tft.setTextColor(MAIN, BLACK);
  tft.setCursor(x, 90); tft.print(buf);
  tft.drawCircle(x + w + 8, 96, 6, MAIN); tft.drawCircle(x + w + 8, 96, 5, MAIN);   // degree sign
  tft.setTextSize(4); tft.setCursor(x + w + 16, 104); tft.print("C");
}

// chatbot reply: word-wrapped, centred lines on the round screen
void drawSayScreen() {
  if (!needDraw) return;
  needDraw = false;
  const int MAXC = 14, MAXL = 5;
  char lines[MAXL][MAXC + 1];
  int n = 0, len = strlen(sayText), i = 0;
  while (i < len && n < MAXL) {
    while (i < len && sayText[i] == ' ') i++;
    int end = imin(i + MAXC, len);
    if (end < len) {                                  // break at the last space that fits
      int sp = end;
      while (sp > i && sayText[sp] != ' ') sp--;
      if (sp > i) end = sp;
    }
    int k = imin(end - i, MAXC);
    memcpy(lines[n], sayText + i, k); lines[n][k] = 0;
    n++; i = end;
  }
  int y = 120 - n * 12;
  for (int l = 0; l < n; l++) centerText(lines[l], y + l * 24, 2, MAIN);
}

void drawMsgScreen() {
  if (!needDraw) return;
  needDraw = false;
  centerText(msgText, 108, 3, MAIN);
}

void drawBinaryScreen() {
  RTCTime t; RTC.getTime(t);
  int s = t.getSeconds();
  if (s == lastShown) return;
  lastShown = s;
  int h = t.getHour(), m = t.getMinutes();
  int digits[6] = {h / 10, h % 10, m / 10, m % 10, s / 10, s % 10};
  const int cx[6] = {50, 78, 106, 134, 162, 190};
  for (int d = 0; d < 6; d++)
    for (int b = 0; b < 4; b++) {
      int y = 168 - b * 30;
      bool on = digits[d] & (1 << b);
      tft.fillCircle(cx[d], y, 10, on ? MAIN : BLACK);
      tft.drawCircle(cx[d], y, 10, on ? MAIN : DIM);
    }
}

void drawSetScreen() {
  RTCTime t; RTC.getTime(t);
  int v = setField == 0 ? t.getHour() : t.getMinutes();
  int blinkOn = ((millis() / 400) % 2);
  int key = v * 4 + setField * 2 + blinkOn;
  if (key == lastShown) return;
  lastShown = key;
  tft.fillRect(0, 60, 240, 120, BLACK);
  centerText(setField == 0 ? "SET HOUR" : "SET MINUTE", 70, 2, DIM);
  char buf[4];
  sprintf(buf, "%02d", v);
  centerText(buf, 100, 6, blinkOn ? MAIN : DIM);
  centerText("SW2 +  SW3 -  SW1 OK", 170, 1, DIM);
}

void adjustTime(int delta) {
  RTCTime t; RTC.getTime(t);
  if (setField == 0) t.setHour((t.getHour() + delta + 24) % 24);
  else             { t.setMinute((t.getMinutes() + delta + 60) % 60); t.setSecond(0); }
  RTC.setTime(t);
  lastShown = -1;
}

// =============================================================
//  PHONE COMMANDS
//    T<seconds>  set clock (local time)     M<n>  mood (0 normal 1 happy 2 love 3 surprised
//    C<n>        colour theme 0-4                     4 dizzy 5 sleepy 6 confused)
//    L<x>,<y>    tilt look (-10..10)        S  shake -> dizzy      N  loud noise -> surprised
//    P           pet (like SW4)             Q1 / Q0  mute / sound on
//    V<0-9>      your voice level while you talk (0 = you stopped)
//    F1 / F0     camera sees a face / lost it   (position comes as L)
//    I... / K    show a picture from the phone / close it (see onCmdWritten)
//    X  clear chat text,  W<text> add up to 19 chars,  Y  show it on the screen
// =============================================================
// every write from the phone goes into a small queue (fast writes would overwrite each other)
const int QN = 8;
char cmdQ[QN][21];
volatile int qHead = 0, qTail = 0;
// ---------- pictures + video frames from the phone ----------
//   I<w>,<h>,<fmt>,<scale>,<clear>   start a picture  (fmt 0 = 16-bit colour, 1 = 8-bit colour)
//   then the pixel bytes arrive on imgChar, row by row; each row is drawn as soon as it is complete
//   K   close the picture and go back to the eyes
int imgW = 0, imgH = 0, imgFmt = 0, imgScale = 2, imgX0 = 0, imgY0 = 0, imgRow = 0, rowFill = 0;
// the picture buffers borrow the eye canvas memory (the eyes are not drawn while a picture
// is up) - the board only has 32 KB of RAM and Bluetooth needs a lot of it
uint8_t  *rowSrc()  { return (uint8_t *)eyeBuf.getBuffer(); }          // 240 bytes
uint16_t *line565() { return eyeBuf.getBuffer() + 256; }               // 240 pixels

void imgHeader(const char *c) {
  int w = 0, h = 0, f = 0, sc = 2, clr = 1;
  sscanf(c + 1, "%d,%d,%d,%d,%d", &w, &h, &f, &sc, &clr);
  if (w < 1 || h < 1 || sc < 1 || w * sc > 240 || h * sc > 240 || w * (f ? 1 : 2) > 240) return;
  imgW = w; imgH = h; imgFmt = f; imgScale = sc;
  imgX0 = (240 - w * sc) / 2; imgY0 = (240 - h * sc) / 2;
  imgRow = 0; rowFill = 0;
  if (mode != M_IMG || clr) { tft.fillScreen(BLACK); lastAcc = -1; }
  mode = M_IMG;
  infoUntil = millis() + 60000;                   // stays up to 60 s after the last picture
  lastInteract = millis();
}

void drawImgRow() {
  int bpp = imgFmt ? 1 : 2;
  for (int x = 0; x < imgW; x++) {
    uint16_t c;
    if (bpp == 2) c = ((uint16_t)rowSrc()[x * 2] << 8) | rowSrc()[x * 2 + 1];
    else {
      uint8_t v = rowSrc()[x];
      c = ((((v >> 5) & 7) * 31 / 7) << 11) | ((((v >> 2) & 7) * 63 / 7) << 5) | ((v & 3) * 31 / 3);
    }
    for (int k = 0; k < imgScale; k++) line565()[x * imgScale + k] = c;
  }
  for (int k = 0; k < imgScale; k++)
    tft.drawRGBBitmap(imgX0, imgY0 + imgRow * imgScale + k, line565(), imgW * imgScale, 1);
}

void onImgWritten(BLEDevice d, BLECharacteristic ch) {
  if (mode != M_IMG || imgRow >= imgH) return;
  const uint8_t *v = ch.value();
  int n = ch.valueLength(), rowBytes = imgW * (imgFmt ? 1 : 2);
  for (int i = 0; i < n && imgRow < imgH; i++) {
    rowSrc()[rowFill++] = v[i];
    if (rowFill == rowBytes) { drawImgRow(); rowFill = 0; imgRow++; }
  }
  infoUntil = millis() + 60000;
}

void onCmdWritten(BLEDevice d, BLECharacteristic ch) {
  // picture start / stop must happen right away, before the picture bytes arrive
  if (ch.valueLength() > 0 && (ch.value()[0] == 'I' || ch.value()[0] == 'K')) {
    char b[21]; int n = imin(ch.valueLength(), 20); memcpy(b, ch.value(), n); b[n] = 0;
    if (b[0] == 'I') imgHeader(b);
    else if (mode == M_IMG) enterEyes();
    return;
  }
  int next = (qHead + 1) % QN;
  if (next == qTail) return;                       // queue full: drop
  int n = imin(ch.valueLength(), 20);
  memcpy(cmdQ[qHead], ch.value(), n);
  cmdQ[qHead][n] = 0;
  qHead = next;
}

void onPhoneConnect(BLEDevice d)    { phoneJustConnected = true; }
void onPhoneDisconnect(BLEDevice d) { phoneJustLeft = true; }

void handleCmd(const char *c) {
  unsigned long now = millis();
  int v = atoi(c + 1);
  switch (c[0]) {
    case 'T': {
      unsigned long e = strtoul(c + 1, NULL, 10);
      if (e > 1700000000UL) { RTCTime t((time_t)e); RTC.setTime(t); timeValid = true; lastShown = -1; }
      break;
    }
    case 'M':
      if (mode != M_EYES && mode != M_SET && mode != M_SAY) enterEyes();
      interact();
      loveUntil = surpriseUntil = dizzyUntil = peekUntil = happyUntil = yawnUntil = 0;
      if (v == 0) settleToNormal();
      if (v == 1) { happyUntil = now + 5000; chirp(); }
      if (v == 2) { loveUntil = now + 4000; loveSnd(); }
      if (v == 3) { surpriseUntil = now + 2500; beep(2000, 30); beep(2600, 50); }
      if (v == 4) { dizzyUntil = now + 3000; boing(); }
      if (v == 5) { yawnUntil = now + 6000; }
      if (v == 6) { peekUntil = now + 4000; }
      break;
    case 'C':
      if (v >= 0 && v < NUM_THEMES && v != theme) {
        theme = v; themeSaveAt = millis() + 3000; applyTheme();
        if (mode == M_EYES) { strcpy(msgText, THEME_NAME[theme]); showInfo(M_MSG, 1000); }
      }
      break;
    case 'L': {
      const char *comma = strchr(c, ',');
      phoneLX = constrain(v, -10, 10);
      phoneLY = comma ? constrain(atoi(comma + 1), -6, 6) : 0;
      if (now - phoneLookAt > 3000) interact();
      phoneLookAt = now;
      break;
    }
    case 'S': if (now > dizzyUntil) { interact(); dizzyUntil = now + random(2000, 3000); boing(); } break;
    case 'N': if (ready(lastNoise)) { interact(); surpriseUntil = now + random(2000, 3000); beep(2000, 30); beep(2600, 50); } break;
    case 'P':
      if (mode != M_EYES && mode != M_SET && mode != M_SAY) enterEyes();
      interact(); happyUntil = now + 3000; chirp();
      break;
    case 'V':
      if (v > 0) {
        if (now >= listenUntil) { talkStart = now; interact(); }
        voiceLevel = imin(v, 9);
        listenUntil = now + 700;
      } else if (now < listenUntil) {                         // you stopped talking
        listenUntil = 0; voiceLevel = 0;
        if (now - talkStart > 1500) { happyUntil = now + 1500; chirp(); }   // it "answers"
      }
      break;
    case 'F':
      if (v == 1 && now - lastFaceSeen > 20000 && now - lastGreet > 30000) {   // hello after a while away
        lastGreet = now; interact(); happyUntil = now + 2500; chirp();
      }
      if (v == 1) lastFaceSeen = now;
      if (now - lastInteract > 5000) interact();             // someone is here: not bored
      break;
    case 'X': sayText[0] = 0; break;
    case 'W': strncat(sayText, c + 1, sizeof(sayText) - 1 - strlen(sayText)); break;
    case 'Y':
      if (sayText[0] && mode != M_SET) {             // reply: typed as subtitles under the eyes
        interact();
        if (mode != M_EYES) enterEyes();
        startSubtitle(sayText);
        beep(1500, 30);
      }
      break;
    case 'Q': silentMode = (v == 1); noTone(BUZZER); if (!silentMode) beep(1500, 60); break;
  }
}

// status for the phone: mood, theme, temperature x10, silent, hh*60+mm
void sendStatus() {
  RTCTime t; RTC.getTime(t);
  char s[32];
  snprintf(s, sizeof(s), "%d,%d,%d,%d,%d", (int)mood, theme, (int)(tempC * 10), silentMode ? 1 : 0,
           t.getHour() * 60 + t.getMinutes());
  statChar.writeValue(s);
}

// =============================================================
//  SETUP + LOOP
// =============================================================
unsigned long nextFrame = 0;

// boot progress under "hello!", so a hang shows where it stopped
void bootStep(const char *s) {
  Serial.print("boot: "); Serial.println(s);
  tft.fillRect(0, 150, 240, 20, BLACK);
  centerText(s, 152, 2, DIM);
}

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < 4; i++) pinMode(SW[i], INPUT);
  pinMode(BUZZER, OUTPUT);
  pinMode(TSOP_PIN, INPUT_PULLUP);
  delay(100);
  for (int i = 0; i < 4; i++) idleLevel[i] = digitalRead(SW[i]);
  attachInterrupt(digitalPinToInterrupt(TSOP_PIN), irISR, FALLING);

  tft.begin(SPI_HZ);
  BLACK = tft.color565(0, 0, 0);
  WHITE = tft.color565(255, 255, 255);
  PINK  = tft.color565(255, 90, 150);
  theme = EEPROM.read(0);                                      // remembered colour
  if (theme < 0 || theme >= NUM_THEMES) theme = 0;
  applyTheme();                                                // sets MAIN, DIM, LIGHT
  tft.fillScreen(BLACK);
  centerText("hello!", 110, 3, MAIN);

  randomSeed(analogRead(POT) * 31 + analogRead(LDR) + micros());
  bootStep("clock");
  RTC.begin();
  setUploadTime();
  chirp();

  bootStep("bluetooth");
  if (BLE.begin()) {
    BLE.setLocalName("DeskMascot");
    BLE.setDeviceName("DeskMascot");
    BLE.setAdvertisedService(mascotSvc);
    mascotSvc.addCharacteristic(cmdChar);
    mascotSvc.addCharacteristic(statChar);
    mascotSvc.addCharacteristic(imgChar);
    BLE.addService(mascotSvc);
    BLE.setEventHandler(BLEConnected, onPhoneConnect);
    BLE.setEventHandler(BLEDisconnected, onPhoneDisconnect);
    cmdChar.setEventHandler(BLEWritten, onCmdWritten);
    imgChar.setEventHandler(BLEWritten, onImgWritten);
    BLE.advertise();
    bleOk = true;
    Serial.println("Bluetooth ready: DeskMascot");
    bootStep("bluetooth ok");
  } else { Serial.println("Bluetooth failed to start - update the R4 WiFi firmware"); bootStep("no bluetooth"); delay(1500); }
  bootStep("sensors");

  long s = 0;
  for (int i = 0; i < 10; i++) { int r = analogRead(LDR); s += LDR_INVERT ? 1023 - r : r; delay(20); }
  light = lightBase = lightSlow = s / 10.0;

  long ts = 0;
  for (int i = 0; i < 32; i++) { ts += analogRead(LM35); delay(5); }
  float measured = (ts / 32.0) * 5000.0 / 1024.0 / 10.0;
  Serial.print("LM35 raw: "); Serial.println(measured);
  if (TEMP_ROOM_NOW > 0) { tempOffset = TEMP_ROOM_NOW - measured; tempC = TEMP_ROOM_NOW; }
  else tempC = measured;

  lastInteract = millis();
  irFlag = false;
  enterEyes();
  nextFrame = micros();
}

void loop() {
  pollButtons();
  readSensors();
  unsigned long now = millis();

  if (irFlag) {                                                // TV remote -> surprised (10 s cooldown)
    irFlag = false;
    if (ready(lastIR)) {
      interact();
      surpriseUntil = now + random(2000, 3000);
      beep(2000, 30); beep(2600, 50);
    }
  }

  // ---------- phone ----------
  saveThemeIfIdle(bleOk && BLE.connected());
  if (bleOk) {
    BLE.poll();
    while (qTail != qHead) {                       // run queued phone commands in order
      char buf[21];
      memcpy(buf, cmdQ[qTail], 21);
      qTail = (qTail + 1) % QN;
      handleCmd(buf);
    }
    if (phoneJustConnected) {
      phoneJustConnected = false;
      interact(); happyUntil = millis() + 3000; chirp();
      strcpy(msgText, "PHONE"); showInfo(M_MSG, 1200);
    }
    if (phoneJustLeft) { phoneJustLeft = false; beep(900, 60); beep(600, 90); }
    static unsigned long lastStat = 0;
    if (BLE.connected() && now - lastStat > 1000) { lastStat = now; sendStatus(); }
  }

  static unsigned long dbg = 0;
  if (now - dbg > 2000) {
    dbg = now;
    Serial.print("light "); Serial.print((int)light);
    Serial.print("  room "); Serial.print((int)lightBase);
    Serial.print("  temp "); Serial.print(tempC, 1);
    Serial.print("  knob "); Serial.println(potVal);
  }

  // ---------- set-time mode ----------
  if (mode == M_SET) {
    if (shortPress == 0) { setField++; lastShown = -1; beep(1200, 40); if (setField > 1) { beep(1600, 80); enterEyes(); return; } }
    if (shortPress == 1) { adjustTime(+1); beep(1500, 20); }
    if (shortPress == 2) { adjustTime(-1); beep(900, 20); }
    drawSetScreen();
    return;
  }

  // ---------- buttons ----------
  if (longPress == 0) { mode = M_SET; setField = 0; lastShown = -1; tft.fillScreen(BLACK); beep(1000, 60); beep(1000, 60); return; }
  if (longPress == 3) { if (mode != M_EYES) enterEyes(); surpriseUntil = now + 2500; beep(2000, 30); beep(2600, 50); }
  if (longPress == 2) {
    silentMode = !silentMode;
    noTone(BUZZER);
    if (!silentMode) beep(1500, 60);
    strcpy(msgText, silentMode ? "MUTE" : "SOUND ON");
    showInfo(M_MSG, 1500);
  }
  if (longPress == 1) {                                        // next eye colour
    nextTheme();
    strcpy(msgText, THEME_NAME[theme]);
    showInfo(M_MSG, 1200);
    beep(1400, 40); beep(1900, 60);
  }

  if (shortPress == 0) {
    if (mode == M_TIME)        { showInfo(M_BINARY, 0); beep(1400, 40); }
    else if (mode == M_BINARY) { enterEyes(); beep(900, 40); }
    else                       { showInfo(M_TIME, 4000); beep(1200, 30); }
  }
  if (shortPress == 1) { showInfo(M_DATE, 3000); beep(1200, 30); }
  if (shortPress == 2) { showInfo(M_TEMP, 3000); beep(1200, 30); }
  if (shortPress == 3) {                                       // petting: 1 press happy, 3 quick presses love
    static unsigned long lastPet = 0;
    static int petCount = 0;
    if (mode != M_EYES) enterEyes();
    petCount = (now - lastPet < 1500) ? petCount + 1 : 1;
    lastPet = now;
    if (petCount >= 3) { loveUntil = now + random(2500, 3500); happyUntil = 0; petCount = 0; loveSnd(); }
    else               { happyUntil = now + 3000; chirp(); }
  }

  // info screens time out back to the eyes (binary clock stays until SW1)
  if ((mode == M_TIME || mode == M_DATE || mode == M_TEMP || mode == M_MSG || mode == M_SAY || mode == M_IMG) && now > infoUntil) enterEyes();

  // ---------- draw ----------
  switch (mode) {
    case M_TIME:   drawTimeScreen();   break;
    case M_DATE:   drawDateScreen();   break;
    case M_TEMP:   drawTempScreen();   break;
    case M_MSG:    drawMsgScreen();    break;
    case M_SAY:    drawSayScreen();    break;
    case M_BINARY: drawBinaryScreen(); break;
    case M_EYES:
      if ((long)(micros() - nextFrame) >= 0) {                 // 24 fps
        nextFrame += 41667;
        if ((long)(micros() - nextFrame) > 200000) nextFrame = micros();
        renderEyes();
      }
      break;
    default: break;
  }
}
