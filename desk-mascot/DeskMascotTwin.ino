/*
  DESK MASCOT - TWIN EYES (two round screens, no green board)
  UNO R4 WiFi + 2x GC9A01 1.28" round screens. One big eye per screen.
  Everything else comes from the phone: tanmay-shivsharan.vercel.app/mascot-remote.html (Bluefy)
    camera -> eyes follow you, voice -> listening face, chat -> subtitles, tilt, shake, moods,
    colours, photos/videos, clock.  No buttons, sensors or sound on the board itself.

  JUNIPER LINK: plug the board into the PC by USB and run ClaudeVoice. She finds the board by herself and
    its eyes follow her: thinking (looks up and away, thought dots), talking (eyes bounce with her voice),
    listening, asleep, her moods, and her replies typed as subtitles. The phone page keeps working at the
    same time over Bluetooth. Juniper lets go of the USB port while the Arduino IDE compiles, so Upload
    still works; close the IDE's Serial Monitor while she's linked (only one program can use the port).
  CHAT WITH CLAUDE: the phone page's chat goes over Bluetooth to the board and on over USB to ClaudeVoice, so
    Claude answers (on your own Claude plan; no API key). The page asks once for the 6-digit code ClaudeVoice
    shows on the eyes, so nobody else in Bluetooth range can talk to her.
  WI-FI (optional): put your network in arduino_secrets.h (see arduino_secrets.example.h) and the board joins it
    instead of using Bluetooth (the R4 can't do both): ClaudeVoice then reaches it without the cable. Works with
    a phone or laptop hotspot or a home network; not with college networks that need a username (WPA2-Enterprise,
    eduroam) or a login web page. Its address shows on the eyes at start.
  Juniper's ways, with or without her: nosy (curious looks round between moods), excited to see you
    come back, thinking dots, a twinkle when something's exciting.

  WIRING (both screens share everything except CS)
    screen pin   LEFT eye   RIGHT eye
    SCL / SCK    D13        D13
    SDA / MOSI   D11        D11
    DC           D9         D9
    RST          D8         D8
    CS           D10        D7      <- the only different wire
    VCC          3.3V       3.3V
    GND          GND        GND
  Libraries: Adafruit GC9A01A, Adafruit GFX, ArduinoBLE

  Crash safety: Bluetooth callbacks only queue data, all drawing happens in loop(),
  the colour is saved only while no phone is connected.
*/
#include "RTC.h"
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include <ArduinoBLE.h>
#include <EEPROM.h>
#include <WiFiS3.h>
#if __has_include("arduino_secrets.h")
#include "arduino_secrets.h"            // WIFI_NAME and WIFI_PASS, kept out of the sketch (and out of git)
#endif
#ifndef WIFI_NAME
#define WIFI_NAME ""                    // empty: Bluetooth for the phone page, as before
#define WIFI_PASS ""
#endif
#ifndef USE_WIFI
#define USE_WIFI 2                      // in arduino_secrets.h: 2 = choose by itself, 1 = always Wi-Fi, 0 = never
#endif

const uint32_t SPI_HZ = 24000000;    // fastest the R4 can do; use 16000000 if you see speckles or stripes
const bool FAST_SPI = true;          // false = old slower drawing, if the screens show garbage
const int FRAME_MS = 41;             // 24 fps
const int ROT_L = 1, ROT_R = 3;      // screens are mounted facing opposite ways (headers outward)
                                      // 0 normal, 1 = 90, 2 = 180, 3 = 270 degrees; swap 1 and 3 if both are upside down
const unsigned long BORED_AFTER = 300000;

// mood numbers must match the phone page (HOT and COLD are unused); new ones go at the end
enum Mood { NORMAL, HAPPY, LOVE, SLEEPY, HOT, COLD, SURPRISED, DIZZY, CONFUSED, SCARED, HIDING, BORED, LISTENING,
            THINKING, TALKING, CURIOUS, EXCITED, SAD, ANNOYED, WINK, NMOODS };
enum Mode { M_EYES, M_TIME, M_DATE, M_MSG, M_PIC, M_STREAM };   // M_STREAM: videos and Juniper visiting, from the PC

Adafruit_GC9A01A eyeL(10, 9, -1), eyeR(7, 9, -1);    // reset pin is handled by hand (shared)
Adafruit_GC9A01A *scr[2] = {&eyeL, &eyeR};
const int RST_PIN = 8;

// each eye is drawn in 5 horizontal strips through this small buffer (a whole screen won't fit in RAM)
const int RW = 160, RH = 170, RX = 40, RY = 30, BAND = 34;
GFXcanvas16 band(RW, BAND);
int bandY = 0;                        // which strip is being drawn

BLEService svc("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0001");
BLECharacteristic cmdCh ("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0002", BLEWrite | BLEWriteWithoutResponse, 20);
BLECharacteristic statCh("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0003", BLERead | BLENotify, 32);
BLECharacteristic imgCh ("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0004", BLEWrite | BLEWriteWithoutResponse, 180);
BLECharacteristic chatCh("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0005", BLERead | BLENotify, 20);   // Claude's replies

uint16_t BLACK = 0, WHITE = 0xFFFF, PINK, MAIN, DIM, LIGHT;
int imin(int a, int b) { return a < b ? a : b; }
int imax(int a, int b) { return a > b ? a : b; }
uint16_t c565(int r, int g, int b) { return ((r & 248) << 8) | ((g & 252) << 3) | (b >> 3); }

// ---------------- colour themes ----------------
const char *THEME[5] = {"AMBER", "BLUE", "CORAL", "LILAC", "GREEN"};
const uint8_t COL[5][3]   = {{255,165,30}, {60,170,255}, {255,110,90}, {200,150,255}, {120,240,140}};
const uint8_t SCARE[5][3] = {{170,210,255}, {255,240,150}, {160,240,255}, {180,255,210}, {225,190,255}};
int theme = 0;
unsigned long saveAt = 0;
void setTheme(int t) {
  theme = t; const uint8_t *c = COL[t];
  MAIN = c565(c[0], c[1], c[2]);
  DIM = c565(c[0] * 43 / 100, c[1] * 43 / 100, c[2] * 43 / 100);
  LIGHT = c565((c[0] + 510) / 3, (c[1] + 510) / 3, (c[2] + 510) / 3);
}

// ---------------- moods ----------------
unsigned long until[NMOODS];
Mood mood = NORMAL, cycleMood = NORMAL;
unsigned long cycleUntil = 0, lastInteract = 0, napUntil = 0, nextNap = 0, nextYawn = 0;
bool napping = false, wasSpecial = false;
int voiceLevel = 0;
unsigned long juniperAt = 0, talkAt = 0;   // Juniper: her last line over USB, her last voice level
char junHeld = 0;                          // the lasting state she set: t thinking, s talking, n listening, z asleep
int talkLevel = 0;
bool juniperLinked() { return juniperAt && millis() - juniperAt < 12000; }
int hourNow() { RTCTime t; RTC.getTime(t); return t.getHour(); }
void hold(Mood m, unsigned long ms) { until[m] = millis() + ms; }
bool on(Mood m) { return millis() < until[m]; }

void interact() {
  if (mood == SLEEPY) { napping = false; until[SLEEPY] = 0; nextNap = millis() + random(40000, 90000); hold(SURPRISED, 1200); }
  else if (mood == BORED) hold(HAPPY, 3000);
  lastInteract = millis();
}

Mood pickMood() {
  unsigned long now = millis();
  int h = hourNow();
  bool special = napping;
  for (int m = 0; m < NMOODS; m++) if (now < until[m]) special = true;
  if (wasSpecial && !special) { cycleMood = NORMAL; cycleUntil = now + random(4000, 7000); }
  wasSpecial = special;
  const Mood first[] = {LOVE, SURPRISED, DIZZY, SCARED, WINK, CONFUSED, LISTENING, TALKING, EXCITED, SAD, ANNOYED, CURIOUS, THINKING};
  for (Mood m : first) if (on(m)) return m;
  if (h < 6) {                                         // night: short naps
    if (napping && now > napUntil) { napping = false; nextNap = now + random(40000, 90000); }
    if (!napping && now >= nextNap) { napping = true; napUntil = now + random(5000, 8000); }
    if (napping) return SLEEPY;
  } else napping = false;
  if (h == 23 && now >= nextYawn) { hold(SLEEPY, 3000); nextYawn = now + random(120000, 300000); }
  if (on(SLEEPY)) return SLEEPY;
  if (on(HAPPY))  return HAPPY;
  if (now - lastInteract > BORED_AFTER) return BORED;
  if (now > cycleUntil) {                              // normal 55 %, happy 25 %, curious 12 % (nosy, like Juniper), confused 8 %
    int r = random(100);
    cycleMood = r < 55 ? NORMAL : r < 80 ? HAPPY : r < 92 ? CURIOUS : (cycleMood == CONFUSED ? NORMAL : CONFUSED);
    cycleUntil = now + (cycleMood == NORMAL ? random(20000, 60000) : cycleMood == HAPPY ? random(8000, 15000) : random(3000, 5000));
  }
  return cycleMood;
}

// ---------------- drawing one eye ----------------
// Each frame: work out every eye's shape once (eyeGeom), then draw and send only the rows that
// changed (the eye plus where it was last frame) in 34-row strips, straight to the screen.
float T, dt, lookX, lookY, blink, pulse, curW[2] = {100, 100}, curH[2] = {120, 120}, curOY[2];
float phoneLX, phoneLY, velW[2], velH[2], sacX, sacY;   // spring speeds; tiny quick eye darts
unsigned long phoneLookAt = 0;
uint8_t eR, eG, eB;
uint16_t eyeCol(float k) { k = k > 1 ? 1 : k; return c565(eR * k, eG * k, eB * k); }
float ease(float rate) { return 1 - exp(-rate * dt); }      // smooth glide, same speed at any frame rate

struct Eye { int cx, cy, w, h, top, bot; float shut; bool full, arc, blush; };
Eye ey[2];
int lastTop[2] = {0, 0}, lastBot[2] = {RH, RH};

// all coordinates are in the 160x170 eye area; bandY shifts them into the current strip
void rr(int x, int y, int w, int h, int r, uint16_t c) { band.fillRoundRect(x, y - bandY, w, h, r, c); }
void rect(int x, int y, int w, int h, uint16_t c)       { band.fillRect(x, y - bandY, w, h, c); }
void circ(int x, int y, int r, uint16_t c)              { band.fillCircle(x, y - bandY, r, c); }
void tri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) { band.fillTriangle(x0, y0 - bandY, x1, y1 - bandY, x2, y2 - bandY, c); }

void eyeGeom(int s) {
  float tw = 100, th = 120, toy = 0, shut = 0;
  int ox = 0, oy = 0, jit = 0, bob = 0;
  bool arc = false, blush = false;                     // arc: a closed happy eye, like Juniper's ^ ^
  switch (mood) {
    case NORMAL:    ox = lookX + sacX; oy = lookY + sacY; shut = blink; break;
    case HAPPY:     tw = 112; th = 64; ox = lookX; bob = 7 * sin(T * 10); arc = blush = true; break;
    case SURPRISED: tw = 120; th = 150; break;
    case SCARED:    tw = 80; th = 100; jit = ((int)(T * 30)) % 2 ? 3 : -3; break;
    case SLEEPY:    tw = 104; shut = 0.55 + 0.1 * sin(T * 1.5); break;
    case BORED:     tw = 108; ox = lookX / 2; shut = 0.45 + 0.55 * blink; break;
    case CONFUSED:  ox = lookX / 2; shut = blink; if (s) { th = 40; toy = -26; } break;
    case HIDING:    th = 8; break;
    case LISTENING: tw = 108; th = 124 + voiceLevel * 3; ox = lookX + sacX; oy = lookY - voiceLevel * 2; shut = blink / 2; break;
    // Juniper's faces
    case THINKING:  tw = 96; th = s ? 104 : 92; ox = 20 + 5 * sin(T * 1.3); oy = -14; shut = 0.18; break;  // up and away, mulling
    case TALKING: { float lv = millis() - talkAt < 400 ? talkLevel : 2 + 2 * sin(T * 9);   // her voice, or a chatty bounce
                    tw = 110 - lv; th = 100 + lv * 4; ox = lookX + sacX; oy = lookY - lv; shut = blink / 2; break; }
    case CURIOUS:   tw = s ? 100 : 112; th = s ? 86 : 132; ox = 22 * sin(T * 2.2); oy = s ? 8 : -6;     // one brow up, nosy look round
                    shut = s ? 0.12 : blink; break;
    case EXCITED:   tw = 114; th = 136; ox = lookX; bob = -(int)fabs(9 * sin(T * 13)); blush = true; break; // wide and bouncing
    case SAD:       tw = 100; th = 92; ox = lookX / 3; oy = 16 + 2 * sin(T * 1.2); shut = blink; break;     // droopy, looking down
    case ANNOYED:   tw = 108; th = 78; ox = lookX / 2; oy = 4; break;                                        // brows down, a flat look
    case WINK:      tw = s ? 112 : 104; th = s ? 64 : 120; ox = lookX; arc = s; blush = true; break;       // a wink, the right eye
    default: break;
  }
  if (!arc && mood != SURPRISED && mood != SCARED) th += (s ? 1 : -1) * lookX * 0.35;   // the eye on the side she looks at grows
  if (shut > 0.2) tw += 10 * shut;                                                       // squash as the lid comes down
  // springy, like Juniper's rig: a new shape overshoots a little and settles
  for (float left = dt; left > 0.0001; left -= 0.02) {                                   // small steps keep it steady
    float h = left < 0.02 ? left : 0.02;
    velW[s] += ((tw - curW[s]) * 170 - velW[s] * 15) * h; curW[s] += velW[s] * h;
    velH[s] += ((th - curH[s]) * 170 - velH[s] * 15) * h; curH[s] += velH[s] * h;
  }
  float k = ease(11);
  curOY[s] += (toy - curOY[s]) * k;
  Eye &e = ey[s];
  e.cx = RW / 2 + ox + jit; e.cy = RH / 2 + oy + (int)curOY[s] + bob;
  e.w = imax(20, curW[s]); e.h = imax(8, curH[s]); e.shut = shut; e.arc = arc; e.blush = blush;
  e.full = mood == LOVE || mood == DIZZY;
  e.top = e.full ? 0 : imax(0, e.cy - e.h / 2 - 8);
  e.bot = e.full ? RH : imin(RH, e.cy + e.h / 2 + (blush ? 26 : 8));
  if (s == 1 && (mood == SLEEPY || mood == CONFUSED || mood == THINKING)) e.top = 0;      // room for the z / ? / dots
}

void bigEye(int side) {                 // (takes a number, not an Eye: the Arduino IDE trips over struct parameters)
  const Eye &e = ey[side];
  int x = e.cx - e.w / 2, y = e.cy - e.h / 2, w = e.w, h = e.h, r = imin(26, h / 2);
  rr(x - 6, y - 6, w + 12, h + 12, r + 6, eyeCol(0.35 + 0.1 * pulse));                 // glow
  rr(x, y, w, h, r, eyeCol(0.85 + 0.15 * pulse));
  if (h > 16) for (int sy = y + 5; sy < y + h - 4; sy += 6)                           // scanlines
    if (sy >= bandY - 2 && sy < bandY + BAND) rect(x + 5, sy, w - 10, 2, eyeCol(0.62));
  int shY = y + (int)fmod(T * 70, h + 40) - 20;                                        // shimmer
  if (h > 30 && shY > y + 4 && shY < y + h - 6) rect(x + 8, shY, w - 16, 3, LIGHT);
  if (h > 50 && !e.arc) {                                                              // her shine: a pixel glint that moves with the look
    int gx = x + w / 5 + (int)(lookX * 0.25), gy = y + (mood == SAD || mood == ANNOYED ? h / 2 : h / 6) + (int)(lookY * 0.25);
    rr(gx, gy, 12, 12, 2, WHITE); rr(gx + 15, gy + 15, 5, 5, 1, LIGHT);
  }
  if (mood == EXCITED && h > 60) {                                                     // twinkle
    int sx = x + w / 4, sy = y + h / 4, k = 7 + (int)(4 * fabs(sin(T * 6 + side)));
    rect(sx - k, sy - 1, 2 * k + 1, 3, WHITE); rect(sx - 1, sy - k, 3, 2 * k + 1, WHITE); circ(sx, sy, 3, WHITE);
  }
  if (e.arc) {                                                                         // closed and happy: an arch
    rr(x + 13, y + h * 4 / 10, w - 26, h, imax(4, r - 10), BLACK);
    rect(x - 8, y + h * 3 / 4, w + 16, h, BLACK);
  }
  int xin = side ? x - 7 : x + w + 7, xout = side ? x + w + 7 : x - 7;              // inner corner is towards the nose
  if (mood == SAD)     tri(xin, y - 8, xout, y - 8, xout, y + h * 45 / 100, BLACK);  // outer corners droop
  if (mood == ANNOYED) tri(xout, y - 8, xin, y - 8, xin, y + h * 45 / 100, BLACK);   // brows slant down to the nose
  if (e.shut > 0.01) {                                                                 // eyelid
    rect(0, 0, RW, y - 6 + (int)(e.shut * (h + 14)), BLACK);
    if (e.shut > 0.85) rr(x, e.cy + h / 2 - 6, w, 6, 3, eyeCol(0.8));
  }
  if (e.blush) {                                                                       // pink cheeks under the outer corners
    int cy = y + (e.arc ? h * 3 / 4 + 6 : h + 10), cx = side ? x + w - 30 : x + 2;
    rr(cx, cy, 28, 12, 6, c565(200, 60, 110));
  }
}

void drawEye(int side) {
  band.fillScreen(BLACK);
  int cx = RW / 2, cy = RH / 2;
  eR = COL[theme][0]; eG = COL[theme][1]; eB = COL[theme][2];
  if (mood == LOVE) {
    int s = 30 + (((int)(T * 4)) % 4 == 0 ? 4 : 0), hy = cy - 12 + (int)(5 * sin(T * 6));
    circ(cx - s * 3 / 4, hy, s, PINK); circ(cx + s * 3 / 4, hy, s, PINK);
    band.fillTriangle(cx - s * 17 / 10, hy + s / 3 - bandY, cx + s * 17 / 10, hy + s / 3 - bandY, cx, hy + 2 * s + 8 - bandY, PINK);
    circ(cx - s, hy - s / 3, 6, WHITE);
    return;
  }
  if (mood == DIZZY) {
    float rot = T * 6 * (side ? -1 : 1);
    for (float a = 0; a < 4 * PI; a += 0.18) circ(cx + 5.5 * a * cos(a + rot), cy + 5.5 * a * sin(a + rot), 5, MAIN);
    return;
  }
  if (mood == SCARED) { eR = SCARE[theme][0]; eG = SCARE[theme][1]; eB = SCARE[theme][2]; }
  if (mood == BORED)  { eR = eR * 7 / 10; eG = eG * 7 / 10; eB = eB * 7 / 10; }
  bigEye(side);
  if (side == 1 && mood == THINKING)                       // her thought dots, rising away from the eye, lit in turn
    for (int i = 0, lit = ((int)(T * 2.5)) % 3; i < 3; i++) circ(36 - 12 * i, 44 - 16 * i, 3 + i, i == lit ? MAIN : DIM);
  if (side == 1 && (mood == SLEEPY || mood == CONFUSED) && bandY == 0) {   // little z / ? in the corner
    band.setTextColor(MAIN);
    band.setTextSize(mood == SLEEPY ? 3 : 4);
    band.setCursor(RW - 34, 2);
    band.print(mood == SLEEPY ? (((int)(T / 0.7)) % 2 ? "Z" : "z") : "?");
  }
}

// send `rows` rows of the strip buffer to screen s in one go
void pushStrip(int s, int y, int rows) {
  uint16_t *p = band.getBuffer();
  if (!FAST_SPI) { scr[s]->drawRGBBitmap(RX, RY + y, p, RW, rows); return; }
  int n = RW * rows;
  for (int i = 0; i < n; i++) p[i] = (p[i] << 8) | (p[i] >> 8);   // the screen wants high byte first
  scr[s]->startWrite();
  scr[s]->setAddrWindow(RX, RY + y, RW, rows);
  SPI.transfer(p, n * 2);                                         // whole strip in one block
  scr[s]->endWrite();
}

void renderEyes() {
  static unsigned long lastAt = 0;
  unsigned long now = millis();
  dt = lastAt ? (now - lastAt) / 1000.0 : 0.04; if (dt > 0.1) dt = 0.1;
  lastAt = now;
  T = now / 1000.0;
  mood = pickMood();
  static unsigned long nextGlance = 3000, glanceEnd = 0, nextBlink = 2000, blinkAt = 0;
  static float gx, gy;
  static bool dbl;
  if (now >= nextGlance) { gx = random(2) ? 18 : -18; gy = random(-8, 6); glanceEnd = now + random(700, 1500); nextGlance = now + random(5000, 10000); }
  float tx = now < glanceEnd ? gx : 0, ty = now < glanceEnd ? gy : 0;
  if (now - phoneLookAt < 1500) { tx = phoneLX * 2; ty = phoneLY * 2; }
  float k = ease(8);
  lookX += (tx - lookX) * k; lookY += (ty - lookY) * k;
  static unsigned long nextDart = 0;                                  // tiny quick darts, so the stare is never dead still
  if (now >= nextDart) { sacX = random(-3, 4); sacY = random(-2, 3); nextDart = now + random(400, 1600); }
  if (now >= nextBlink) { blinkAt = now; dbl = random(100) < 15; nextBlink = now + random(2000, 6000); }
  unsigned long b = now - blinkAt;
  blink = b < 180 ? sin(b / 180.0 * PI) : (dbl && b >= 240 && b < 420) ? sin((b - 240) / 180.0 * PI) : 0;
  pulse = 0.5 + 0.5 * sin(T * 2.5);
  for (int s = 0; s < 2; s++) {
    eyeGeom(s);
    int top = imin(ey[s].top, lastTop[s]), bot = imax(ey[s].bot, lastBot[s]);   // also wipe last frame
    lastTop[s] = ey[s].top; lastBot[s] = ey[s].bot;
    for (bandY = top; bandY < bot; bandY += BAND) {
      drawEye(s);
      pushStrip(s, bandY, imin(BAND, bot - bandY));
    }
  }
  drawSubtitle();
  static int frames = 0; static unsigned long fpsAt = 0;         // frame rate in the Serial Monitor
  frames++;
  if (now - fpsAt >= 2000) { char f[16]; snprintf(f, sizeof(f), "fps: %.1f", frames * 1000.0 / (now - fpsAt)); toPC(f); frames = 0; fpsAt = now; }
}

// ---------------- subtitles (chat replies, typed under the right eye) ----------------
char say[84], subL[3][26];
int subN = 0, subTotal = 0, subDrawn = 0;
unsigned long subStart = 0, subUntil = 0;
void startSubtitle() {
  subN = subTotal = 0;
  int len = strlen(say), i = 0;
  while (i < len && subN < 3) {
    while (i < len && say[i] == ' ') i++;
    int end = imin(i + 24, len);
    if (end < len) { int sp = end; while (sp > i && say[sp] != ' ') sp--; if (sp > i) end = sp; }
    int k = imin(end - i, 24);
    memcpy(subL[subN], say + i, k); subL[subN][k] = 0; subTotal += k; subN++; i = end;
  }
  subDrawn = 0; subStart = millis(); subUntil = subStart + subTotal * 40UL + 4000;
  scr[1]->fillRect(0, 202, 240, 38, BLACK);
}
void drawSubtitle() {
  if (!subN) return;
  if (millis() > subUntil) { scr[1]->fillRect(0, 202, 240, 38, BLACK); subN = 0; return; }
  int want = imin(subTotal, (millis() - subStart) / 40), n = 0;
  scr[1]->setTextSize(1); scr[1]->setTextColor(LIGHT, BLACK);
  for (int l = 0; l < subN; l++) {
    int len = strlen(subL[l]);
    for (int c = 0; c < len; c++, n++) {
      if (n < subDrawn) continue;
      if (n >= want) { subDrawn = want; return; }
      scr[1]->setCursor(120 - len * 3 + c * 6, 203 + l * 10); scr[1]->print(subL[l][c]);
    }
  }
  subDrawn = want;
}

// ---------------- clock screens (hours left eye, minutes right eye) ----------------
Mode mode = M_EYES;
unsigned long infoUntil = 0;
int lastShown = -1;
char msg[16], msg2[16];                 // msg2: a different message for the right eye (the Wi-Fi address)
const char *MON[12] = {"JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"};
void text(int s, const char *t, int y, int size, uint16_t c) {
  scr[s]->setTextSize(size); scr[s]->setTextColor(c, BLACK);
  scr[s]->setCursor(120 - (int)strlen(t) * 3 * size, y); scr[s]->print(t);
}
void clearBoth() { scr[0]->fillScreen(BLACK); scr[1]->fillScreen(BLACK); }
void toEyes() { mode = M_EYES; clearBoth(); subDrawn = 0; for (int s = 0; s < 2; s++) { lastTop[s] = 0; lastBot[s] = RH; } }
void show(Mode m, unsigned long ms) { mode = m; infoUntil = millis() + ms; lastShown = -1; clearBoth(); }
void flashMsg(const char *s, unsigned long ms, const char *right = "") {
  strncpy(msg, s, 15); msg[15] = 0; strncpy(msg2, right, 15); msg2[15] = 0; show(M_MSG, ms);
}

void drawInfo() {
  RTCTime t; RTC.getTime(t);
  int h = t.getHour(), m = t.getMinutes();
  if (mode == M_TIME && h * 60 + m == lastShown) return;
  if (mode != M_TIME && lastShown == 0) return;
  lastShown = mode == M_TIME ? h * 60 + m : 0;
  char b[12];
  for (int s = 0; s < 2; s++) scr[s]->fillRect(20, 70, 200, 110, BLACK);
  if (mode == M_TIME) {
    sprintf(b, "%d", h % 12 ? h % 12 : 12); text(0, b, 85, 9, MAIN);
    sprintf(b, "%02d", m); text(1, b, 85, 9, MAIN);
    text(1, h < 12 ? "AM" : "PM", 160, 2, DIM);
  }
  if (mode == M_DATE) {
    sprintf(b, "%d", t.getDayOfMonth()); text(0, b, 85, 9, MAIN);
    text(1, MON[Month2int(t.getMonth()) - 1], 95, 6, MAIN);
  }
  if (mode == M_MSG) text(0, msg, 108, 3, MAIN), text(1, msg2[0] ? msg2 : msg, 108, 3, MAIN);
}

// ---------------- pictures (same picture on both eyes) ----------------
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
  if (mode != M_PIC || clr) clearBoth();
  mode = M_PIC; infoUntil = millis() + 60000;
}
void picDrain() {
  uint8_t  *row = (uint8_t *)band.getBuffer();          // borrows the eye strip buffer
  uint16_t *line = band.getBuffer() + 256;
  int rowBytes = imW * (imFmt ? 1 : 2);
  for (int done = 0; done < 3 && rTail != rHead && imRow < imH; ) {
    row[imFill++] = ring[rTail]; rTail = (rTail + 1) % RING;
    if (imFill < rowBytes) continue;
    for (int x = 0; x < imW; x++) {
      uint16_t c;
      if (!imFmt) c = (row[2 * x] << 8) | row[2 * x + 1];
      else { uint8_t v = row[x]; c = ((v >> 5) * 31 / 7) << 11 | (((v >> 2) & 7) * 63 / 7) << 5 | (v & 3) * 31 / 3; }
      for (int k = 0; k < imSc; k++) line[x * imSc + k] = c;
    }
    for (int s = 0; s < 2; s++) for (int k = 0; k < imSc; k++) scr[s]->drawRGBBitmap(imX, imY + imRow * imSc + k, line, imW * imSc, 1);
    imFill = 0; imRow++; done++; infoUntil = millis() + 60000;
    if (imRow >= imH) { picOpen = false; rHead = rTail = 0; }      // finished: ready for the next one
  }
}

// ---------------- phone commands ----------------
// T clock  M mood  C colour  L look  S shake  N noise  P pet  V voice  F face
// X/W/Y chat subtitle  I/K picture  D0 show time  D1 show date  J Juniper (see fromJuniper)
// A/B/E chat for Claude (A + the code, B + text, E send), G show the code: passed on to ClaudeVoice
// R from ClaudeVoice: a piece of Claude's reply, passed on to the phone
// The same commands also come from Juniper over USB (or Wi-Fi), one per line (pictures only over Bluetooth).
const int QN = 16;
char q[QN][21];
volatile int qHead = 0, qTail = 0;
volatile bool joined = false, phoneLeft = false;
bool bleOk = false;
unsigned long talkStart = 0, lastFace = 0, lastGreet = 0, cdNoise = 0;

void onCmd(BLEDevice, BLECharacteristic ch) {          // callbacks only copy data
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
  for (int i = 0; i < ch.valueLength(); i++) { int nx = (rHead + 1) % RING; if (nx == rTail) break; ring[rHead] = v[i]; rHead = nx; }
}
void onJoin(BLEDevice) { joined = true; }
void onLeave(BLEDevice) { phoneLeft = true; }

// Wi-Fi mode: ClaudeVoice connects to this port instead of using the cable
// Choosing by itself (USE_WIFI 2): it starts on Bluetooth, so the phone page works. If 20 s go by with neither
// ClaudeVoice on the USB cable nor a phone connected (on a power bank, say), it restarts on Wi-Fi. On Wi-Fi, if
// ClaudeVoice turns up on the cable it goes back to Bluetooth (cable + Bluetooth gives both). If the network
// isn't there it goes back to Bluetooth and waits 5 minutes before trying again. Unplugged and plugged back in,
// it always starts on Bluetooth. (The R4 can't swap the two while running, so it notes the next one and restarts.)
const int NEXT = 1;                      // EEPROM byte: how to start next time
enum Next { N_BLE = 0, N_WIFI = 1, N_BLE_FAILED = 2 };
const bool haveWifi = WIFI_NAME[0] != 0;
bool wifiMode = false, autoMode = false;
unsigned long usbJunAt = 0;                // when ClaudeVoice last wrote on the cable
unsigned long noWifiUntil = 0;
WiFiServer tcp(8766);
WiFiClient pc;
bool wifiUp = false;
void restartAs(int next) { EEPROM.write(NEXT, next); delay(50); NVIC_SystemReset(); }

// a line to ClaudeVoice, over USB and Wi-Fi
void toPC(const char *s) {
  Serial.println(s);
  if (wifiUp && pc && pc.connected()) pc.println(s);
}

// Juniper's lines (USB or Wi-Fi) are put in the same queue as the phone's commands
// ---------------- frames from the PC: videos, and Juniper herself visiting ----------------
// Z<screens>,<x left>,<x right>,<y>,<w>,<h>,<format>,<scale>,<clear>  then w*h pixels (format 0: 2 bytes each,
// RGB565 high byte first; 1: 1 byte, RGB332), drawn at x,y on the left (screens 1) and/or right (2) screen, each
// pixel scale x scale. Answered with "z" once drawn, so the PC never sends faster than the screens draw.
// "Ze" ends it (back to the eyes); so do 3 s without a frame.
Stream *zIn = nullptr;
int zMask, zXL, zXR, zY, zW, zH, zFmt, zSc, zRow, zFill;
unsigned long zAt = 0, streamAt = 0;
bool showing() { return mode == M_PIC || mode == M_STREAM; }   // something's on the screens: eyes stay away
void zStart(Stream &in, const char *c) {
  if (c[1] == 'e') { if (mode == M_STREAM) toEyes(); return; }
  int m = 3, xl = 0, xr = 0, y = 0, w = 0, h = 0, f = 0, sc = 1, clr = 0;
  sscanf(c + 1, "%d,%d,%d,%d,%d,%d,%d,%d,%d", &m, &xl, &xr, &y, &w, &h, &f, &sc, &clr);
  if (w < 1 || h < 1 || sc < 1 || sc > 8 || w * sc > 240 || h * sc > 240 || w * (f ? 1 : 2) > 480) { in.println("z!"); return; }
  zMask = m; zXL = xl; zXR = xr; zY = y; zW = w; zH = h; zFmt = f; zSc = sc; zRow = zFill = 0;
  if (mode != M_STREAM || clr) { clearBoth(); subDrawn = 0; }
  mode = M_STREAM; zIn = &in; zAt = streamAt = millis();
}
void zRead() {
  uint8_t  *row = (uint8_t *)band.getBuffer();          // borrows the eye strip buffer (the eyes aren't drawn now)
  uint16_t *blk = band.getBuffer() + 256;
  int rowBytes = zW * (zFmt ? 1 : 2), lw = zW * zSc;
  unsigned long t0 = millis();
  while (zIn && millis() - t0 < 25) {                   // a little at a time, so Bluetooth and the rest keep going
    int n = zIn->available();
    if (n <= 0) break;
    zFill += zIn->readBytes(row + zFill, imin(n, rowBytes - zFill));
    if (zFill < rowBytes) continue;
    for (int x = 0; x < zW; x++) {
      uint16_t c;
      if (!zFmt) c = (row[2 * x] << 8) | row[2 * x + 1];
      else { uint8_t v = row[x]; c = ((v >> 5) * 31 / 7) << 11 | (((v >> 2) & 7) * 63 / 7) << 5 | (v & 3) * 31 / 3; }
      for (int k = 0; k < zSc; k++) blk[x * zSc + k] = c;
    }
    for (int k = 1; k < zSc; k++) memcpy(blk + k * lw, blk, lw * 2);
    for (int s = 0; s < 2; s++) if (zMask & (1 << s)) scr[s]->drawRGBBitmap(s ? zXR : zXL, zY + zRow * zSc, blk, lw, zSc);
    zFill = 0; zAt = millis();
    if (++zRow >= zH) { zIn->println("z"); zIn = nullptr; streamAt = millis(); }
  }
  if (zIn && millis() - zAt > 2000) zIn = nullptr;       // the rest never came: give up on that one
}

char usbBuf[41], netBuf[41];             // (plain arrays: the Arduino IDE trips over struct parameters)
int usbN = 0, netN = 0;
void readLines(Stream &in, char *buf, int &n) {
  for (int i = 0; i < 256 && zIn != &in && in.available() > 0; i++) {   // (stops when a frame's pixels follow)
    char ch = in.read();
    if (ch != '\n' && ch != '\r') { if (n < 40) buf[n++] = ch; continue; }
    if (!n) continue;
    buf[n] = 0; n = 0;
    if (strchr("IABEG", buf[0])) continue;             // pictures and phone chat only come over Bluetooth
    if (buf[0] == 'J' && &in == &Serial) usbJunAt = millis() | 1;
    if (buf[0] == 'Z') { zStart(in, buf); continue; }
    buf[20] = 0;
    int nx = (qHead + 1) % QN;
    if (nx != qTail) { memcpy(q[qHead], buf, 21); qHead = nx; }
  }
}

// J + one letter, from Juniper. Lasting states (she repeats them every few seconds, so they end
// by themselves if she's closed or the cable comes out): t thinking, s0-s9 talking with her voice level,
// n listening, z asleep, i none of those.  Moods: h happy, e excited, c curious, w surprised,
// q confused, v love, f nervous, d dizzy, u sad, a annoyed.  k + digits shows the chat code.
// ? asks who this is, 0 means she's closing.
void junClear() {                       // end the lasting state she set (not moods the phone set)
  if (junHeld == 't') until[THINKING] = 0;
  if (junHeld == 's') until[TALKING] = 0;
  if (junHeld == 'n') { until[LISTENING] = 0; voiceLevel = 0; }
  if (junHeld == 'z') until[SLEEPY] = 0;
  junHeld = 0;
}
void fromJuniper(const char *c) {
  unsigned long now = millis();
  char k = c[1];
  if (k == '?') { toPC("DESKMASCOT JUNIPER 2"); return; }
  if (k == 'k') { char a[4] = {0}; strncpy(a, c + 2, 3); flashMsg(a, 30000, c + 5); return; }   // 123 456, one half each eye
  if (k == '0') { juniperAt = 0; junClear(); return; }
  bool fresh = !juniperLinked(), same = k == junHeld;
  juniperAt = now;
  if (fresh) { interact(); hold(HAPPY, 2500); if (mode == M_EYES) flashMsg("JUNIPER", 1200); }
  if (strchr("tsnzi", k) && !same) junClear();
  switch (k) {
    case 't': hold(THINKING, 8000); break;
    case 's': talkLevel = constrain(atoi(c + 2), 0, 9); talkAt = now; hold(TALKING, 8000); break;
    case 'n': voiceLevel = 3; hold(LISTENING, 8000); break;
    case 'z': hold(SLEEPY, 8000); break;
    case 'h': hold(HAPPY, 3000); break;
    case 'e': hold(EXCITED, 3000); break;
    case 'c': hold(CURIOUS, 4000); break;
    case 'w': hold(SURPRISED, 1500); break;
    case 'q': hold(CONFUSED, 3000); break;
    case 'v': hold(LOVE, 3000); break;
    case 'f': hold(SCARED, 2500); break;
    case 'd': hold(DIZZY, 2500); break;
    case 'u': hold(SAD, 4000); break;
    case 'a': hold(ANNOYED, 3000); break;
  }
  if (k && strchr("tsnz", k)) junHeld = k;
  if (!same && k != 'z' && k != 'i' && !fresh) interact();   // her doings wake it up; her falling asleep doesn't
  if (!fresh && (k == 't' || k == 's' || k == 'n') && mode != M_EYES && !showing()) toEyes();
}

void handle(const char *c) {
  unsigned long now = millis();
  int v = atoi(c + 1);
  const Mood PICK[12] = {NORMAL, HAPPY, LOVE, SURPRISED, DIZZY, SLEEPY, CONFUSED, CURIOUS, THINKING, EXCITED, SAD, ANNOYED};
  switch (c[0]) {
    case 'T': { unsigned long e = strtoul(c + 1, 0, 10); if (e > 1700000000UL) { RTCTime t((time_t)e); RTC.setTime(t); } break; }
    case 'M':
      if (mode != M_EYES && !showing()) { toEyes(); }
      interact();
      for (int m = 0; m < NMOODS; m++) until[m] = 0;
      if (v > 0 && v < 12) hold(PICK[v], v == 1 ? 5000 : v == 5 ? 6000 : v == 6 || v == 7 ? 4000 : v == 8 ? 5000 : 3000);
      else { cycleMood = NORMAL; cycleUntil = now + random(4000, 7000); }
      break;
    case 'C': if (v >= 0 && v < 5 && v != theme) { setTheme(v); saveAt = now + 3000; if (mode == M_EYES) flashMsg(THEME[v], 1000); } break;
    case 'L': { const char *k = strchr(c, ','); phoneLX = constrain(v, -10, 10); phoneLY = k ? constrain(atoi(k + 1), -6, 6) : 0;
                if (now - phoneLookAt > 3000) interact();
                phoneLookAt = now; break; }
    case 'S': if (!on(DIZZY)) { interact(); hold(DIZZY, 2500); } break;
    case 'N': if (!cdNoise || now - cdNoise > 10000) { cdNoise = now; interact(); hold(SURPRISED, 2500); } break;
    case 'P': if (mode != M_EYES && !showing()) { toEyes(); }
              interact(); hold(WINK, 700); hold(HAPPY, 3000); break;      // a wink, then happy
    case 'V':
      if (v > 0) { if (!on(LISTENING)) { talkStart = now; interact(); } voiceLevel = imin(v, 9); hold(LISTENING, 700); }
      else if (on(LISTENING)) { until[LISTENING] = 0; voiceLevel = 0; if (now - talkStart > 1500) hold(HAPPY, 1500); }
      break;
    case 'F':
      if (v == 1 && now - lastFace > 20000 && now - lastGreet > 30000) { lastGreet = now; interact(); hold(EXCITED, 1200); hold(HAPPY, 3000); }
      if (v == 1) lastFace = now;
      if (now - lastInteract > 5000) interact();
      break;
    case 'X': say[0] = 0; break;
    case 'W': strncat(say, c + 1, sizeof(say) - 1 - strlen(say)); break;
    case 'Y': if (say[0] && mode != M_STREAM) { interact(); if (mode != M_EYES) toEyes(); startSubtitle(); } break;
    case 'I': picStart(c); break;
    case 'K': if (mode == M_PIC) toEyes(); break;
    case 'D': show(v ? M_DATE : M_TIME, 4000); break;
    case 'J': fromJuniper(c); break;
    case 'A': case 'B': case 'E': case 'G':            // the phone's chat, on to ClaudeVoice (P marks it as the phone's)
      { char out[23] = "P"; strncat(out, c, 21); toPC(out); }
      if (c[0] == 'E' && !juniperLinked() && bleOk) chatCh.writeValue("!pc");   // nobody there to answer
      if (c[0] == 'G' && !juniperLinked()) flashMsg("NO PC", 3000);              // the code lives on the PC
      break;
    case 'R': if (bleOk && BLE.connected()) chatCh.writeValue((const uint8_t *)(c + 1), strlen(c + 1)); break;
  }
}

void sendStatus() {                    // mood, colour, no temperature (-9999), not muted, minutes, Juniper linked
  RTCTime t; RTC.getTime(t);
  char s[32];
  snprintf(s, sizeof(s), "%d,%d,-9999,0,%d,%d", (int)mood, theme, t.getHour() * 60 + t.getMinutes(), juniperLinked() ? 1 : 0);
  statCh.writeValue(s);
}

void setUploadTime() {
  const char *mons = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char m[4] = {0}; int d = 1, y = 2026, hh = 12, mm = 0, ss = 0;
  sscanf(__DATE__, "%3s %d %d", m, &d, &y); sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);
  const char *p = strstr(mons, m);
  RTCTime t(d, static_cast<Month>(p ? (p - mons) / 3 : 0), y, hh, mm, ss, DayOfWeek::MONDAY, SaveLight::SAVING_TIME_INACTIVE);
  RTC.setTime(t);
}

void setup() {
  Serial.begin(115200);
  pinMode(RST_PIN, OUTPUT);                            // reset both screens together, once
  digitalWrite(RST_PIN, HIGH); delay(10); digitalWrite(RST_PIN, LOW); delay(20); digitalWrite(RST_PIN, HIGH); delay(150);
  pinMode(10, OUTPUT); pinMode(7, OUTPUT); digitalWrite(10, HIGH); digitalWrite(7, HIGH);   // both deselected
  scr[0]->begin(SPI_HZ); scr[1]->begin(SPI_HZ);
  scr[0]->setRotation(ROT_L); scr[1]->setRotation(ROT_R);
  PINK = c565(255, 90, 150);
  int saved = EEPROM.read(0);
  setTheme(saved < 5 ? saved : 0);
  clearBoth();
  text(0, "hel", 110, 3, MAIN); text(1, "lo!", 110, 3, MAIN);
  randomSeed(micros() ^ analogRead(A0) ^ (analogRead(A1) << 10));
  RTC.begin();
  setUploadTime();

  int next = EEPROM.read(NEXT);
  if (next != N_BLE) EEPROM.write(NEXT, N_BLE);        // just this once: plugged in again, it starts on Bluetooth
  autoMode = haveWifi && USE_WIFI == 2;
  wifiMode = haveWifi && (USE_WIFI == 1 || (autoMode && next == N_WIFI));
  if (next == N_BLE_FAILED) noWifiUntil = 5UL * 60 * 1000;
  if (wifiMode) {                                      // Wi-Fi instead of Bluetooth
    clearBoth(); text(0, "wi-fi", 110, 3, MAIN); text(1, "...", 110, 3, MAIN);
    if (WiFi.begin(WIFI_NAME, WIFI_PASS) == WL_CONNECTED) {
      for (int i = 0; i < 40 && WiFi.localIP() == IPAddress(0, 0, 0, 0); i++) delay(100);
      tcp.begin(); wifiUp = true;
    }
  }
  if (wifiUp) {
    char ip[20], a[16], b[16];                         // show its address: 192.168 | .137.23
    IPAddress me = WiFi.localIP();
    snprintf(ip, sizeof(ip), "%d.%d.%d.%d", me[0], me[1], me[2], me[3]);
    snprintf(a, sizeof(a), "%d.%d", me[0], me[1]); snprintf(b, sizeof(b), ".%d.%d", me[2], me[3]);
    Serial.print("wifi: "); Serial.println(ip);
    lastInteract = millis(); toEyes(); flashMsg(a, 8000, b);
    return;
  }
  if (wifiMode) { clearBoth(); text(0, "no", 110, 3, MAIN); text(1, "wi-fi", 110, 3, MAIN); delay(2000); }
  if (wifiMode && autoMode) restartAs(N_BLE_FAILED);   // back to Bluetooth, cleanly
  if (BLE.begin()) {
    BLE.setLocalName("DeskMascot"); BLE.setDeviceName("DeskMascot");
    BLE.setAdvertisedService(svc);
    svc.addCharacteristic(cmdCh); svc.addCharacteristic(statCh); svc.addCharacteristic(imgCh); svc.addCharacteristic(chatCh);
    BLE.addService(svc);
    BLE.setEventHandler(BLEConnected, onJoin); BLE.setEventHandler(BLEDisconnected, onLeave);
    cmdCh.setEventHandler(BLEWritten, onCmd); imgCh.setEventHandler(BLEWritten, onImg);
    BLE.advertise();
    bleOk = true;
  } else { text(1, "no bluetooth", 150, 1, DIM); delay(2000); }
  lastInteract = millis();
  toEyes();
}

void loop() {
  unsigned long now = millis();
  if (bleOk) BLE.poll();
  if (zIn) zRead();                                                    // a frame from the PC, coming in
  readLines(Serial, usbBuf, usbN);                                     // Juniper, over USB
  if (wifiUp) {                                                        // ... or over Wi-Fi
    WiFiClient c = tcp.accept();
    if (c) pc = c;
    if (pc && pc.connected()) readLines(pc, netBuf, netN);
    static unsigned long checked = 0;
    if (now - checked > 60000) { checked = now; if (WiFi.status() != WL_CONNECTED) { WiFi.begin(WIFI_NAME, WIFI_PASS); tcp.begin(); } }
  }
  while (qTail != qHead) { char c[21]; memcpy(c, q[qTail], 21); qTail = (qTail + 1) % QN; handle(c); }
  if (autoMode) {                                                      // choosing Wi-Fi or Bluetooth by itself
    static unsigned long busyAt = 0;
    bool onCable = usbJunAt && now - usbJunAt < 15000;                 // she says something at least every 4 s
    if (onCable || (bleOk && BLE.connected())) busyAt = now;           // the cable or a phone is in use
    if (wifiUp && onCable) restartAs(N_BLE);                           // on the PC's cable: Bluetooth gives both
    if (bleOk && now - busyAt > 20000 && now > noWifiUntil) {
      clearBoth(); text(0, "to", 110, 3, MAIN); text(1, "wi-fi", 110, 3, MAIN); delay(800);
      restartAs(N_WIFI);
    }
  }
  if (bleOk) {
    if (joined) { joined = false; interact(); hold(HAPPY, 3000); flashMsg("PHONE", 1200); }
    if (phoneLeft) { phoneLeft = false; BLE.advertise(); }
    static unsigned long st = 0;
    bool conn = BLE.connected();
    if (conn && !picOpen && now - st > 1000) { st = now; sendStatus(); }   // quiet while a picture arrives
    if (saveAt && now > saveAt && !conn) { saveAt = 0; if (EEPROM.read(0) != theme) EEPROM.write(0, theme); }
  }
  if (mode == M_PIC) picDrain();
  else if (mode == M_STREAM) { if (!zIn && now - streamAt > 3000) toEyes(); }   // the PC stopped sending
  else if (mode != M_EYES) { drawInfo(); if (now > infoUntil) toEyes(); }
  static unsigned long beat = 0;                                       // "still here" for the PC's Wi-Fi link
  if (mode != M_EYES && now - beat > 2000) { beat = now; toPC("."); }
  if (mode == M_PIC && now > infoUntil) toEyes();

  static unsigned long nextFrame = 0;
  if (mode == M_EYES && now >= nextFrame) {                           // 24 fps, steady pacing
    nextFrame += FRAME_MS;
    if (now - nextFrame > 200) nextFrame = now;                      // fell far behind: catch up
    renderEyes();
  }
}
