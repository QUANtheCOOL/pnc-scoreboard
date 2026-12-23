// PNC Park scoreboard: live Pittsburgh Pirates scores on a 2.8" screen,
// runners on the base LEDs, and the edge strip celebrating home runs.
//
// Board:  ESP32-S3 DevKitC-1 N16R8 (Arduino IDE board "ESP32S3 Dev Module",
//         esp32 by Espressif, version 3.x). See HOW-TO-FLASH.txt for the settings.
// Libraries (Library Manager): Adafruit GFX Library, Adafruit ILI9341, FastLED,
//         WiFiManager (by tzapu), ArduinoJson (by Benoit Blanchon, v7)
//
// What it shows
//   - Game on:        score, R H E, inning, balls/strikes/outs, runners (screen + base LEDs)
//   - Game today:     first pitch time and a countdown
//   - Game over:      final score, a fireworks show behind the skyline when the Pirates win
//                     (smaller fireworks on Pirates home runs and grand slams)
//   - No game today:  next game and last result
//   - Off-season:     days to Opening Day, spring training start, last game
//   - Replay:         every hour when nothing is live, it replays the Pirates' last win
//                     (from MLB's data, play by play) so the LEDs get to show off.
//                     Press BOOT (or the phone page's button) for a replay any time.
//
// Phone page: http://pnc-scoreboard.local, or the address shown on the screen, from a phone on
// the same Wi-Fi. Replay, fireworks, brightness, night mode, time zone, status, and (with the PIN)
// firmware updates, the update link, Wi-Fi setup and restart. Nothing on it needs the buttons.
//
// Updates without USB: install a .bin from the phone page, or let the board fetch one from the
// update link (version.txt + firmware.bin, checked every 6 hours). A new version that doesn't
// come up properly is undone automatically. See HOW-TO-FLASH.txt.
//
// Wi-Fi setup: on first start, when the saved Wi-Fi can't be found, or from the phone page
// (or BOOT held 3 s) the screen shows a QR code. Scan it, join "PNC-Scoreboard-Setup", pick
// the home Wi-Fi. Settings are kept after power-off. (Don't hold BOOT while plugging in: that
// puts the chip in its download mode and the scoreboard won't start.)
//
// Bench testing over USB: open the Serial Monitor at 115200 and type "help".

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFiManager.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <esp_netif.h>
#include <ArduinoJson.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <FastLED.h>
#include <vector>
#include <time.h>
struct FwWriter;   // declared early so the Arduino IDE's auto-made function list knows the name

// ---------- Settings you may change ----------
#define USE_QR 1              // set to 0 if the sketch won't compile because of qrcode.h
#define ROTATION 1            // 1 or 3: landscape. Try 3 if the picture is upside down
#define INVERT_COLORS 0       // set to 1 if colors look like a photo negative
#define TFT_SPI_HZ 10000000   // 10 MHz worked on your bench. Try 27000000 once wires are soldered
#define HOME_LED 1            // 1: base chain is Home, 1B, 2B, 3B. 0: 3-base layout (1B, 2B, 3B)
#define STRIP_N 15            // LEDs on the strip (set to the real count if you cut it shorter)
#define SKY_N   15            // LEDs in the row behind the skyline, counted from the data-in end.
                              // 60/m strip across the 11x14 box is about 16. 0 = use the whole strip.
#define TOP_N    0            // optional second row along the top of the sky, wired on after the
                              // skyline row and running back the other way. 0 = no top row.
#define MAX_MILLIAMPS 2000    // LED power cap. Keep under your supply's rating minus ~500 mA
const int   TEAM_ID  = 134;   // Pittsburgh Pirates
const char* AP_NAME  = "PNC-Scoreboard-Setup";
#define HOSTNAME "pnc-scoreboard"   // phone page at http://pnc-scoreboard.local

// Firmware version. Raise it by 1 for every build you publish for automatic updates, and put the
// same number in version.txt next to firmware.bin.
#define FW_VERSION 2
#define FW_DATE    "2026-12-23e"
// Where the board looks for updates: this folder must hold version.txt and firmware.bin.
// A GitHub release works: https://github.com/USER/REPO/releases/latest/download/
// Can also be changed on the phone page (Maintenance).
const char* DEFAULT_UPDATE_URL = "https://github.com/QUANtheCOOL/pnc-scoreboard/releases/latest/download/";
const char* DEFAULT_PIN = "1979";   // PIN for the phone page's Maintenance section; change it there
// Defaults for settings that can also be changed on the setup page:
const char* DEFAULT_TZ     = "ET";    // ET, CT, MT, AZ or PT
const int   DEFAULT_BRIGHT = 40;      // LED brightness, 5 to 100 percent
const int   DEFAULT_REPLAY = 60;      // replay a saved game every N minutes when nothing is on (0 = never)
const char* DEFAULT_QUIET  = "23-7";  // LEDs off between these hours unless a game is on ("" = never)

#if USE_QR && __has_include("qrcode.h")
  #include "qrcode.h"   // ESP-IDF QR generator, included in esp32 core 3.x
  #define HAVE_QR 1
#else
  #define HAVE_QR 0
#endif

// ---------- Pins (from your bench wiring) ----------
#define TFT_CS    10
#define TFT_DC     9
#define TFT_RST    8
#define TFT_MOSI  11
#define TFT_SCK   12
#define STRIP_PIN  4   // through the 74AHCT125 to J2
#define BASE_PIN   5   // through the 74AHCT125 to J3
#define BOOT_BTN   0

#if HOME_LED
  #define BASE_N 4
  const int LED_HOME = 0, LED_3B = 1, LED_2B = 2, LED_1B = 3;   // chain order Home > 3B > 2B > 1B (as wired)
#else
  #define BASE_N 3
  const int LED_HOME = -1, LED_1B = 0, LED_2B = 1, LED_3B = 2;  // chain order 1B > 2B > 3B
#endif

Adafruit_ILI9341 tft(&SPI, TFT_DC, TFT_CS, TFT_RST);
GFXcanvas16* canvas = nullptr;   // off-screen frame (in PSRAM) so redraws don't flicker
CRGB strip[STRIP_N];
CRGB bases[BASE_N];
Preferences prefs;

// Colors (RGB565)
#define C_BLACK  0x0000
#define C_WHITE  0xFFFF
#define C_GOLD   0xFDC4   // Pirates gold, about #FDB827
#define C_GREY   0x8410
#define C_DGREY  0x31A6
#define C_GREEN  0x2E89
#define C_RED    0xE8E4
#define C_FIELD  0x0A42   // dark green panel
#define STR2(x) #x
#define STR(x) STR2(x)
#define FW_VERSION_STR STR(FW_VERSION)

// ---------- Settings ----------
String tzCode, quietText, testDate, adminPin;
int brightPct, replayEveryMin;
long replayPkSetting = 0;   // 0 = automatic (last Pirates win)

// ---------- Game data ----------
struct Side { int id = 0; String abbr; int runs = 0, hits = -1, errors = -1; bool hasScore = false; };
struct GameView {
  bool valid = false;
  long gamePk = 0;
  String gameType, state, detailed, officialDate, venue;
  time_t start = 0;
  Side away, home;
  int inning = 0; String inningState; bool top = true;
  int balls = 0, strikes = 0, outs = 0;
  uint8_t bases = 0;          // bit 0 = 1B, bit 1 = 2B, bit 2 = 3B
  String lastEvent;
  bool pirHome() const { return home.id == TEAM_ID; }
  Side& pir()  { return pirHome() ? home : away; }
  Side& opp()  { return pirHome() ? away : home; }
};

struct SeasonInfo {
  bool valid = false;
  GameView lastFinal, lastWin, next, nextRegular, nextSpring;
};

struct Step {           // one moment of a replayed game
  uint8_t kind;         // 0 pitch, 1 play, 2 home run, 3 run scored, 4 half-inning, 5 final
  uint8_t inning; bool top;
  uint8_t balls, strikes, outs, bases;
  uint8_t away, home, awayH, homeH;
  uint8_t rbi; bool pirBatting;
  uint16_t holdMs;
  char text[26];
};

enum Mode { M_BOOT, M_LIVE, M_PREGAME, M_FINAL, M_POSTPONED, M_IDLE, M_OFFSEASON, M_REPLAY, M_NODATA };
enum Fx   { FX_NONE, FX_RUN, FX_HR, FX_SLAM, FX_WIN, FX_HELLO };
// FX_WIN is the post-game fireworks show behind the skyline (about 25 seconds).

// Shared between the network task (core 0) and the screen/LED loop (core 1)
SemaphoreHandle_t lock;
struct Shared {
  GameView today; bool haveToday = false;
  SeasonInfo season;
  String netError;
  uint32_t version = 0;
  Fx fxRequest = FX_NONE;
  bool replayWanted = false, replayReady = false, replayFailed = false;
  std::vector<Step> steps;
  GameView replayGame;
  time_t lastOkAt = 0;                       // last time MLB answered
  // firmware updates
  String updBase, updMsg; bool autoUpd = true, updBusy = false, updServerOk = false;
  int updPct = 0, updRemote = 0, updRequest = 0; time_t lastCheck = 0;
} S;

// Owned by the main loop
GameView view;            // what the screen shows
SeasonInfo season;
Mode mode = M_BOOT;
String netError;
uint32_t seenVersion = 0;
bool replaying = false;
std::vector<Step> rsteps;
GameView rgame;
size_t rIdx = 0; uint32_t rStepAt = 0;
uint32_t lastReplayEnd = 0, bootAt = 0;
bool needRedraw = true; uint32_t lastDraw = 0;
Fx fx = FX_NONE; uint32_t fxStart = 0, fxLen = 0;
uint32_t homeFlashUntil = 0;

time_t testOffset = 0;    // shifts "today" for bench tests (Serial: date YYYY-MM-DD)

void buildSteps(JsonArray plays, bool pirHome, std::vector<Step>& out);

// ---------- Time helpers ----------
long daysFromCivil(int y, unsigned m, unsigned d) {   // days since 1970-01-01
  y -= m <= 2;
  const long era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (long)doe - 719468;
}
long dayNum(const String& ymd) {   // "2027-03-25" -> day number, -1 if bad
  int y, m, d;
  if (sscanf(ymd.c_str(), "%d-%d-%d", &y, &m, &d) != 3) return -1;
  return daysFromCivil(y, m, d);
}
time_t parseIso(const char* s) {   // "2027-03-25T17:05:00Z" (UTC)
  int y, mo, d, h, mi, se = 0;
  if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &se) < 5) return 0;
  return (time_t)daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60 + se;
}
time_t vnow() { return time(nullptr) + testOffset; }
bool timeOk() { return time(nullptr) > 1700000000; }
String ymd(time_t t) { struct tm lt; localtime_r(&t, &lt); char b[11]; strftime(b, sizeof b, "%Y-%m-%d", &lt); return b; }
String todayStr() { return ymd(vnow()); }
String clockText(time_t t) {
  struct tm lt; localtime_r(&t, &lt);
  int h = lt.tm_hour % 12; if (!h) h = 12;
  char b[10]; snprintf(b, sizeof b, "%d:%02d %s", h, lt.tm_min, lt.tm_hour < 12 ? "AM" : "PM");
  return b;
}
const char* MONTHS[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
const char* WDAYS[]  = {"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
String shortDate(const String& d, bool withDay = false, bool withYear = false) {   // "2027-03-25" -> "Thu Mar 25"
  int y, m, dd; if (sscanf(d.c_str(), "%d-%d-%d", &y, &m, &dd) != 3 || m < 1 || m > 12) return d;
  String s;
  if (withDay) { long n = daysFromCivil(y, m, dd); s += WDAYS[(int)((n % 7 + 11) % 7)]; s += " "; }
  s += MONTHS[m - 1]; s += " "; s += dd;
  if (withYear) { s += ", "; s += y; }
  return s;
}
const char* posixTz(const String& code) {
  if (code.equalsIgnoreCase("CT")) return "CST6CDT,M3.2.0,M11.1.0";
  if (code.equalsIgnoreCase("MT")) return "MST7MDT,M3.2.0,M11.1.0";
  if (code.equalsIgnoreCase("AZ")) return "MST7";
  if (code.equalsIgnoreCase("PT")) return "PST8PDT,M3.2.0,M11.1.0";
  return "EST5EDT,M3.2.0,M11.1.0";
}
bool quietNow() {
  int a, b;
  if (sscanf(quietText.c_str(), "%d-%d", &a, &b) != 2 || !timeOk()) return false;
  time_t t = time(nullptr); struct tm lt; localtime_r(&t, &lt);
  int h = lt.tm_hour;
  return a <= b ? (h >= a && h < b) : (h >= a || h < b);
}

// ---------- Teams ----------
String teamAbbr(int id, const String& name) {
  switch (id) {
    case 108: return "LAA"; case 109: return "ARI"; case 110: return "BAL"; case 111: return "BOS";
    case 112: return "CHC"; case 113: return "CIN"; case 114: return "CLE"; case 115: return "COL";
    case 116: return "DET"; case 117: return "HOU"; case 118: return "KC";  case 119: return "LAD";
    case 120: return "WSH"; case 121: return "NYM"; case 133: return "ATH"; case 134: return "PIT";
    case 135: return "SD";  case 136: return "SEA"; case 137: return "SF";  case 138: return "STL";
    case 139: return "TB";  case 140: return "TEX"; case 141: return "TOR"; case 142: return "MIN";
    case 143: return "PHI"; case 144: return "ATL"; case 145: return "CWS"; case 146: return "MIA";
    case 147: return "NYY"; case 158: return "MIL";
  }
  String s = name; s.replace(" ", ""); s = s.substring(0, 3); s.toUpperCase();   // e.g. college teams in spring
  return s.length() ? s : "???";
}

// ---------- Settings storage ----------
void loadSettings() {
  prefs.begin("pncboard", true);
  tzCode         = prefs.getString("tz", DEFAULT_TZ);
  brightPct      = prefs.getInt("bright", DEFAULT_BRIGHT);
  replayEveryMin = prefs.getInt("replay", DEFAULT_REPLAY);
  quietText      = prefs.getString("quiet", DEFAULT_QUIET);
  testDate       = prefs.getString("testdate", "");
  replayPkSetting = prefs.getLong("replaypk", 0);
  adminPin       = prefs.getString("pin", DEFAULT_PIN);
  S.updBase      = prefs.getString("updurl", DEFAULT_UPDATE_URL);
  S.autoUpd      = prefs.getBool("autoupd", true);
  prefs.end();
  brightPct = constrain(brightPct, 5, 100);
}
void saveSettings() {
  prefs.begin("pncboard", false);
  prefs.putString("tz", tzCode); prefs.putInt("bright", brightPct); prefs.putInt("replay", replayEveryMin);
  prefs.putString("quiet", quietText); prefs.putString("testdate", testDate); prefs.putLong("replaypk", replayPkSetting);
  prefs.end();
}
void applyTestDate() {
  testOffset = 0;
  long target = dayNum(testDate);
  if (target < 0 || !timeOk()) return;
  long realDay = dayNum(ymd(time(nullptr)));
  testOffset = (time_t)(target - realDay) * 86400;
}

// ---------- Drawing helpers ----------
Adafruit_GFX& G() { return canvas ? (Adafruit_GFX&)*canvas : (Adafruit_GFX&)tft; }
void present() { if (canvas) tft.drawRGBBitmap(0, 0, canvas->getBuffer(), 320, 240); }

// align: 0 left, 1 center, 2 right. y is the text baseline.
void txt(const String& s, int x, int y, const GFXfont* f, uint16_t color, int align = 0) {
  Adafruit_GFX& g = G();
  g.setFont(f); g.setTextSize(1); g.setTextColor(color);
  int16_t bx, by; uint16_t w, h;
  g.getTextBounds(s, 0, 0, &bx, &by, &w, &h);
  int cx = align == 0 ? x : align == 1 ? x - (int)w / 2 - bx : x - (int)w - bx;
  g.setCursor(cx, y); g.print(s);
}
int txtWidth(const String& s, const GFXfont* f) {
  Adafruit_GFX& g = G(); g.setFont(f); g.setTextSize(1);
  int16_t bx, by; uint16_t w, h; g.getTextBounds(s, 0, 0, &bx, &by, &w, &h); return w;
}
void header(const String& left, const String& right, uint16_t bg = C_GOLD, uint16_t fg = C_BLACK) {
  G().fillRect(0, 0, 320, 30, bg);
  txt(left, 8, 21, &FreeSansBold12pt7b, fg);
  if (right.length()) txt(right, 312, 20, &FreeSansBold9pt7b, fg, 2);
}
void baseDiamond(int cx, int cy, int r, bool on) {   // one base as a small diamond
  Adafruit_GFX& g = G();
  uint16_t c = on ? C_GOLD : C_DGREY;
  g.fillTriangle(cx - r, cy, cx, cy - r, cx + r, cy, c);
  g.fillTriangle(cx - r, cy, cx, cy + r, cx + r, cy, c);
}
void dots(int x, int y, int n, int lit, uint16_t color) {
  for (int i = 0; i < n; i++) {
    if (i < lit) G().fillCircle(x + i * 20, y, 7, color);
    else G().drawCircle(x + i * 20, y, 7, C_DGREY);
  }
}
String ordinal(int n) {
  int m = n % 100; const char* suf = "th";
  if (m < 11 || m > 13) { if (n % 10 == 1) suf = "st"; else if (n % 10 == 2) suf = "nd"; else if (n % 10 == 3) suf = "rd"; }
  return String(n) + suf;
}
// Two-line word wrap in a box, 9pt
void wrap2(const String& s, int x, int y, int w, uint16_t color) {
  String a = s, b;
  while (txtWidth(a, &FreeSansBold9pt7b) > w) {
    int sp = a.lastIndexOf(' ');
    if (sp <= 0) break;
    b = a.substring(sp + 1) + (b.length() ? " " + b : ""); a = a.substring(0, sp);
  }
  txt(a, x, y, &FreeSansBold9pt7b, color);
  if (b.length()) { while (b.length() > 1 && txtWidth(b, &FreeSansBold9pt7b) > w) b.remove(b.length() - 1); txt(b, x, y + 20, &FreeSansBold9pt7b, color); }
}

// ---------- Screens ----------
void drawScoreRows(GameView& v, bool showHE, bool showBatting) {
  Adafruit_GFX& g = G();
  txt("R", 215, 50, &FreeSansBold9pt7b, C_GREY, 1);
  if (showHE) { txt("H", 262, 50, &FreeSansBold9pt7b, C_GREY, 1); txt("E", 300, 50, &FreeSansBold9pt7b, C_GREY, 1); }
  Side* rows[2] = { &v.away, &v.home };
  for (int i = 0; i < 2; i++) {
    Side& s = *rows[i];
    int y = 92 + i * 46;
    bool pir = s.id == TEAM_ID;
    uint16_t c = pir ? C_GOLD : C_WHITE;
    if (showBatting && ((i == 0) == v.top)) g.fillTriangle(4, y - 22, 4, y - 6, 13, y - 14, C_GOLD);
    txt(s.abbr, 18, y, &FreeSansBold24pt7b, c);
    txt(s.hasScore ? String(s.runs) : "-", 215, y, &FreeSansBold24pt7b, c, 1);
    if (showHE) {
      txt(s.hits >= 0 ? String(s.hits) : "-", 262, y - 4, &FreeSansBold12pt7b, C_WHITE, 1);
      txt(s.errors >= 0 ? String(s.errors) : "-", 300, y - 4, &FreeSansBold12pt7b, C_WHITE, 1);
    }
  }
  g.drawFastHLine(0, 152, 320, C_DGREY);
}

void drawGameScreen(GameView& v, bool isReplay) {
  Adafruit_GFX& g = G();
  g.fillScreen(C_BLACK);
  String inn;
  if (v.inningState == "Middle") inn = "MID " + ordinal(v.inning);
  else if (v.inningState == "End") inn = "END " + ordinal(v.inning);
  else inn = String(v.top ? "TOP " : "BOT ") + ordinal(v.inning);
  if (v.inning <= 0) inn = "PLAY BALL";
  String right = isReplay ? (v.officialDate.length() ? "REPLAY " + shortDate(v.officialDate) : String("DEMO")) : clockText(time(nullptr));
  if (!isReplay && v.detailed.indexOf("Delay") >= 0) right = "DELAYED";
  header(inn, right);
  drawScoreRows(v, true, true);

  // Runners on a little diamond (2B top, 1B right, 3B left)
  int cx = 62, cy = 196;
  bool between = v.inningState == "Middle" || v.inningState == "End";
  uint8_t b = between ? 0 : v.bases;
  baseDiamond(cx, cy - 26, 12, b & 2);
  baseDiamond(cx + 28, cy + 2, 12, b & 1);
  baseDiamond(cx - 28, cy + 2, 12, b & 4);
  g.fillTriangle(cx - 7, cy + 28, cx + 7, cy + 28, cx, cy + 36, C_WHITE);   // home plate

  // Count and outs
  txt("B", 132, 178, &FreeSansBold9pt7b, C_GREY);
  txt("S", 132, 204, &FreeSansBold9pt7b, C_GREY);
  txt("O", 132, 230, &FreeSansBold9pt7b, C_GREY);
  dots(160, 172, 3, between ? 0 : v.balls, C_GREEN);
  dots(160, 198, 2, between ? 0 : v.strikes, C_RED);
  dots(160, 224, 2, between ? 0 : min(v.outs, 2), C_GOLD);
  if (v.outs >= 3 && !between) txt("3", 202, 230, &FreeSansBold9pt7b, C_GOLD);

  // Last play
  if (v.lastEvent.length()) wrap2(v.lastEvent, 222, 182, 96, v.lastEvent == "Home Run" || v.lastEvent == "Grand Slam" ? C_GOLD : C_WHITE);
}

void drawPregame(GameView& v) {
  G().fillScreen(C_BLACK);
  bool spring = v.gameType == "S";
  header(spring ? "SPRING TRAINING" : "GAME DAY", clockText(time(nullptr)));
  String match = v.away.abbr + "  @  " + v.home.abbr;
  txt(match, 160, 90, &FreeSansBold24pt7b, C_WHITE, 1);
  txt(clockText(v.start), 160, 140, &FreeSansBold24pt7b, C_GOLD, 1);
  long mins = (long)(v.start - time(nullptr)) / 60;
  String cd = mins <= 0 ? String("First pitch any minute now")
            : mins >= 1440 ? "First pitch in " + String(mins / 1440) + " days"
            : "First pitch in " + (mins >= 60 ? String(mins / 60) + "h " : String("")) + String(mins % 60) + "m";
  if (v.detailed.indexOf("Delay") >= 0) cd = v.detailed;
  txt(cd, 160, 178, &FreeSansBold12pt7b, C_WHITE, 1);
  if (v.venue.length()) txt(v.venue, 160, 222, &FreeSansBold9pt7b, C_GREY, 1);
}

void drawFinal(GameView& v) {
  G().fillScreen(C_BLACK);
  String h = "FINAL"; if (v.inning > 9) h += "/" + String(v.inning);
  header(h, clockText(time(nullptr)));
  drawScoreRows(v, v.away.hits >= 0, false);
  bool won = v.pir().runs > v.opp().runs;
  if (won) {
    G().fillRect(0, 168, 320, 52, C_GOLD);
    txt("PIRATES WIN!", 160, 205, &FreeSansBold18pt7b, C_BLACK, 1);
  } else {
    txt("We'll get 'em next time", 160, 205, &FreeSansBold12pt7b, C_GREY, 1);
  }
}

String replayHint() {   // footer on the idle and off-season screens: where the phone page is
  if (WiFi.status() == WL_CONNECTED) return "Phone: " + WiFi.localIP().toString();
  return "Press BOOT for a replay";
}
String resultLine(GameView& g) {   // "W 4-2 at DET, Sep 27"
  bool won = g.pir().runs > g.opp().runs;
  String s = won ? "W " : "L ";
  s += String(g.pir().runs) + "-" + String(g.opp().runs);
  s += g.pirHome() ? " vs " : " at ";
  s += g.opp().abbr + ", " + shortDate(g.officialDate);
  return s;
}
String nextLine(GameView& g) {     // "Tue Apr 6, 7:05 PM vs CHC"
  return shortDate(g.officialDate, true) + ", " + clockText(g.start) + (g.pirHome() ? " vs " : " at ") + g.opp().abbr;
}

void drawIdle() {
  G().fillScreen(C_BLACK);
  header("PIRATES", clockText(time(nullptr)));
  txt("NEXT GAME", 14, 62, &FreeSansBold9pt7b, C_GREY);
  if (season.next.valid) {
    txt(shortDate(season.next.officialDate, true), 14, 96, &FreeSansBold18pt7b, C_GOLD);
    txt(clockText(season.next.start) + (season.next.pirHome() ? "  vs " : "  at ") + season.next.opp().abbr, 14, 126, &FreeSansBold12pt7b, C_WHITE);
  } else txt("Not scheduled yet", 14, 96, &FreeSansBold12pt7b, C_WHITE);
  G().drawFastHLine(0, 145, 320, C_DGREY);
  txt("LAST GAME", 14, 172, &FreeSansBold9pt7b, C_GREY);
  if (season.lastFinal.valid) txt(resultLine(season.lastFinal), 14, 204, &FreeSansBold12pt7b, C_WHITE);
  txt(replayHint(), 160, 234, &FreeSansBold9pt7b, C_DGREY, 1);
}

void drawOffseason() {
  G().fillScreen(C_BLACK);
  header("PIRATES", clockText(time(nullptr)));
  long today = dayNum(todayStr());
  if (season.nextRegular.valid) {
    long days = dayNum(season.nextRegular.officialDate) - today;
    if (days <= 0) {
      txt("OPENING DAY", 160, 92, &FreeSansBold24pt7b, C_GOLD, 1);
      txt("is today!", 160, 126, &FreeSansBold18pt7b, C_WHITE, 1);
    } else {
      txt(String(days), 92, 104, &FreeSansBold24pt7b, C_GOLD, 1);
      txt(days == 1 ? "DAY TO" : "DAYS TO", 150, 78, &FreeSansBold12pt7b, C_WHITE);
      txt("OPENING DAY", 150, 104, &FreeSansBold12pt7b, C_WHITE);
    }
    txt(nextLine(season.nextRegular), 160, 140, &FreeSansBold9pt7b, C_WHITE, 1);
  } else {
    txt("See you in the spring", 160, 100, &FreeSansBold18pt7b, C_GOLD, 1);
  }
  if (season.nextSpring.valid && (!season.nextRegular.valid || season.nextSpring.start < season.nextRegular.start))
    txt("Spring training: " + shortDate(season.nextSpring.officialDate) + (season.nextSpring.pirHome() ? " vs " : " at ") + season.nextSpring.opp().abbr,
        160, 172, &FreeSansBold9pt7b, C_GOLD, 1);
  G().drawFastHLine(0, 186, 320, C_DGREY);
  if (season.lastFinal.valid) txt("Last game: " + resultLine(season.lastFinal), 160, 210, &FreeSansBold9pt7b, C_GREY, 1);
  txt(replayHint(), 160, 234, &FreeSansBold9pt7b, C_DGREY, 1);
}

void drawMessage(const String& a, const String& b = "", uint16_t color = C_WHITE) {
  G().fillScreen(C_BLACK);
  header("PNC PARK", "");
  txt(a, 160, 120, &FreeSansBold12pt7b, color, 1);
  if (b.length()) txt(b, 160, 150, &FreeSansBold9pt7b, C_GREY, 1);
  present();
}

void redraw() {
  switch (mode) {
    case M_LIVE:      drawGameScreen(view, false); break;
    case M_REPLAY:    drawGameScreen(view, true); break;
    case M_PREGAME:   drawPregame(view); break;
    case M_FINAL:     drawFinal(view); break;
    case M_POSTPONED: G().fillScreen(C_BLACK); header("TODAY", clockText(time(nullptr)));
                      txt(view.away.abbr + "  @  " + view.home.abbr, 160, 100, &FreeSansBold24pt7b, C_WHITE, 1);
                      txt(view.detailed, 160, 150, &FreeSansBold18pt7b, C_GOLD, 1); break;
    case M_IDLE:      drawIdle(); break;
    case M_OFFSEASON: drawOffseason(); break;
    default: {
      G().fillScreen(C_BLACK); header("PNC PARK", "");
      txt(netError.length() ? "Can't reach MLB" : "Loading the schedule", 160, 115, &FreeSansBold12pt7b, C_WHITE, 1);
      if (netError.length()) txt(netError, 160, 145, &FreeSansBold9pt7b, C_GREY, 1);
      txt("Trying again shortly", 160, 175, &FreeSansBold9pt7b, C_GREY, 1);
      if (WiFi.status() == WL_CONNECTED) txt(replayHint(), 160, 234, &FreeSansBold9pt7b, C_DGREY, 1);
    }
  }
  if (WiFi.status() != WL_CONNECTED && mode != M_REPLAY) G().fillCircle(312, 236, 3, C_RED);   // small "no Wi-Fi" dot
  present();
  lastDraw = millis(); needRedraw = false;
}

// ---------- Wi-Fi setup screen ----------
#if HAVE_QR
void drawQr(esp_qrcode_handle_t q) {
  int n = esp_qrcode_get_size(q);
  int box = 150, scale = box / (n + 4), size = scale * (n + 4);
  int x0 = 320 - size - 10, y0 = 50;
  tft.fillRect(x0, y0, size, size, ILI9341_WHITE);
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      if (esp_qrcode_get_module(q, x, y))
        tft.fillRect(x0 + (x + 2) * scale, y0 + (y + 2) * scale, scale, scale, ILI9341_BLACK);
}
#endif

void showSetupScreen(WiFiManager*) {
  tft.fillScreen(ILI9341_BLACK);
  tft.fillRect(0, 0, 320, 30, C_GOLD);
  tft.setFont(&FreeSansBold12pt7b); tft.setTextColor(C_BLACK);
  tft.setCursor(8, 21); tft.print("Wi-Fi setup");
  tft.setFont(nullptr); tft.setTextSize(1); tft.setTextColor(ILI9341_WHITE);
  int y = 50;
  const char* lines[] = {
    "1. Scan the QR code", "   with your phone camera", "",
    "2. Join the network:", "", "",
    "3. Pick your home Wi-Fi", "   and type its password", "",
    "Nobody there? It retries the", "saved Wi-Fi in 10 minutes"
  };
  for (auto l : lines) { tft.setCursor(8, y); tft.print(l); y += 13; }
  tft.setTextColor(C_GOLD); tft.setCursor(8, 50 + 13 * 4); tft.print(AP_NAME);
#if HAVE_QR
  String wifiQr = String("WIFI:T:nopass;S:") + AP_NAME + ";;";
  esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
  cfg.display_func = drawQr;
  esp_qrcode_generate(&cfg, wifiQr.c_str());
#endif
  tft.setTextColor(ILI9341_LIGHTGREY);
  tft.setCursor(8, 222); tft.print("Setup page: 192.168.4.1");
}

// Black-and-gold look for the Wi-Fi setup page (added after WiFiManager's own style, so it wins).
// Kept small and free of web fonts so it loads fast in a phone's Wi-Fi sign-in window.
const char PORTAL_HEAD[] PROGMEM = R"PNCCSS(<meta name="theme-color" content="#0a0a0a"><style>
html,body,body.invert{background:#0a0a0a!important;color:#f2f2f2;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,Arial,sans-serif;margin:0;text-align:left}
.wrap{display:block!important;max-width:440px;margin:0 auto;padding:26px 18px 40px;min-width:0!important}
.wrap:before{content:"P";display:block;width:60px;height:60px;margin:4px auto 14px;border-radius:17px;background:#FDB827;color:#000;font:900 36px/60px Georgia,serif;text-align:center;box-shadow:0 8px 26px rgba(253,184,39,.3)}
h1{font-size:23px;text-align:center;margin:0 0 4px;color:#fff!important;background:none!important}
h3{font-size:12px;text-align:center;color:#8a8a8a;font-weight:700;margin:0 0 24px;letter-spacing:1.5px;text-transform:uppercase}
br{line-height:4px}
button,input[type=submit]{background:#FDB827!important;color:#000!important;font-weight:800!important;font-size:18px!important;line-height:1.1!important;padding:19px 16px!important;border-radius:15px!important;border:0!important;width:100%;margin:8px 0;box-shadow:0 6px 20px rgba(253,184,39,.25)}
form[action*=refresh] button{background:#1c1c1c!important;color:#f2f2f2!important;border:1px solid #333!important;box-shadow:none;font-size:15px!important;padding:14px!important}
input,select{background:#151515!important;color:#fff!important;border:1px solid #333!important;border-radius:13px!important;padding:15px 14px!important;font-size:17px!important;margin:6px 0 12px!important;width:100%}
input:focus,select:focus{outline:2px solid #FDB827;border-color:transparent!important}
input[type=checkbox]{width:22px!important;height:22px;accent-color:#FDB827;margin:0 8px 0 0!important;vertical-align:middle;padding:0!important}
label{display:block;font-weight:700;font-size:14px;color:#cfcfcf;margin-top:10px}
label[for=showpass]{display:inline;font-weight:500;color:#aaa}
a,body.invert a{color:#fff!important;text-decoration:none!important}
a[href="#p"]{display:block;padding:17px 70px 17px 16px;background:#151515;border:1px solid #2a2a2a;border-radius:14px;font-size:17px;font-weight:700;margin:8px 0 0}
a[href="#p"]:active{background:#222;border-color:#FDB827}
.q{float:right;margin:-38px 14px 0 0!important;filter:invert(1);opacity:.85}
.msg{background:#151515!important;border:1px solid #333!important;border-left:5px solid #FDB827!important;border-radius:13px;color:#ddd!important;padding:16px!important}
hr{border:0;border-top:1px solid #2a2a2a;margin:18px 0}
.wrap:after{content:"Pittsburgh Pirates scoreboard";display:block;text-align:center;color:#555;font-size:12px;margin-top:30px;letter-spacing:.5px}
</style>)PNCCSS";

void connectWifi(bool forcePortal) {
  WiFiManager wm;
  // Only the time zone is asked here; everything else is on the phone page once it's online.
  String tzSel = "<label for='tzs'>Time zone</label><select id='tzs' onchange=\"document.getElementById('tz').value=this.value\">";
  const char* tzs[][2] = { {"ET", "Eastern (Pittsburgh)"}, {"CT", "Central (Chicago)"}, {"MT", "Mountain (Denver, Idaho)"},
                           {"AZ", "Arizona"}, {"PT", "Pacific (Los Angeles)"} };
  for (auto& z : tzs) tzSel += String("<option value='") + z[0] + "'" + (tzCode == z[0] ? " selected" : "") + ">" + z[1] + "</option>";
  tzSel += "</select>";
  WiFiManagerParameter pTzSel(tzSel.c_str());
  WiFiManagerParameter pTz("tz", "", tzCode.c_str(), 3, "type='hidden'", WFM_NO_LABEL);
  wm.addParameter(&pTzSel); wm.addParameter(&pTz);

  static const char* menu[] = { "wifi" };   // one button: pick a network
  wm.setMenu(menu, 1);
  wm.setTitle("PNC Park Scoreboard");
  wm.setCustomHeadElement(PORTAL_HEAD);
  wm.setShowInfoUpdate(false);
  wm.setShowInfoErase(false);
  wm.setHostname(HOSTNAME);
  wm.setWebServerCallback([&wm]() {   // runs before WiFiManager adds its pages, so these win
    auto nope = [&wm]() { wm.server->send(404, "text/plain", "Not here"); };
    wm.server->on("/update", nope); wm.server->on("/u", nope);   // no firmware uploads on the open setup network
    wm.server->on("/erase", nope); wm.server->on("/info", nope); wm.server->on("/param", nope);
  });
  wm.setAPCallback(showSetupScreen);
  wm.setConnectTimeout(20);
  wm.setConfigPortalTimeout(600);   // after 10 minutes with no setup, restart and try the saved Wi-Fi again

  drawMessage("Connecting to Wi-Fi...");
  bool ok = forcePortal ? wm.startConfigPortal(AP_NAME) : wm.autoConnect(AP_NAME);
  if (!ok) { drawMessage("No Wi-Fi yet", "Restarting...", C_RED); delay(3000); ESP.restart(); }

  String t = String(pTz.getValue()); t.trim(); t.toUpperCase();
  if (t == "ET" || t == "CT" || t == "MT" || t == "AZ" || t == "PT") tzCode = t;
  saveSettings();
}

// ---------- Name lookups (DNS) ----------
// On Dec 23 the board's lookups started failing a minute or so after start-up (github.com and
// statsapi.mlb.com both came back 0.0.0.0) while the Wi-Fi stayed up. So: after connecting, add
// Cloudflare and Google as backup DNS servers behind the router's, and if a lookup still fails,
// put the public servers first for the rest of the session (a restart goes back to the router's).
IPAddress routerDns;
bool dnsSwapped = false;
int dnsFailStreak = 0;        // lookups in a row that failed even with the public servers

void dnsSet(int idx, IPAddress a) {   // idx 0 main, 1 backup, 2 fallback
  esp_netif_t* n = WiFi.STA.netif();
  if (!n) return;
  esp_netif_dns_info_t d = {};
  d.ip.type = ESP_IPADDR_TYPE_V4;
  d.ip.u_addr.ip4.addr = (uint32_t)a;
  esp_netif_set_dns_info(n, (esp_netif_dns_type_t)idx, &d);
}
String dnsList() {
  return WiFi.dnsIP(0).toString() + ", " + WiFi.dnsIP(1).toString() + ", " + WiFi.dnsIP(2).toString() + (dnsSwapped ? " (public first)" : "");
}
bool isV4(const IPAddress& a) { return a.type() == IPv4 && a != IPAddress(0, 0, 0, 0); }
// The Verizon router later hands out an IPv6 lookup server (seen Dec 23: 2600:...::1 replaced
// 192.168.1.1 as the main one), which this board can't reach, so every lookup stalled before
// falling back. Keep the main server on IPv4: put the router's IPv4 one (or Cloudflare) back.
void dnsPinV4() {
  for (int i = 0; i < 3; i++) {
    IPAddress cur = WiFi.dnsIP(i);
    if (isV4(cur)) continue;
    IPAddress want = i == 0 ? (dnsSwapped ? IPAddress(1, 1, 1, 1) : (isV4(routerDns) ? routerDns : IPAddress(1, 1, 1, 1)))
                   : i == 1 ? (dnsSwapped ? IPAddress(8, 8, 8, 8) : IPAddress(1, 1, 1, 1))
                            : (dnsSwapped ? (isV4(routerDns) ? routerDns : IPAddress(9, 9, 9, 9)) : IPAddress(8, 8, 8, 8));
    dnsSet(i, want);
    Serial.printf("[dns] server %d was %s, set back to %s\n", i, cur.toString().c_str(), want.toString().c_str());
  }
}
void dnsAddBackups() {   // right after Wi-Fi connects (and again after every reconnect)
  if (isV4(WiFi.dnsIP(0))) routerDns = WiFi.dnsIP(0);
  dnsSwapped = false;
  dnsSet(1, IPAddress(1, 1, 1, 1));
  dnsSet(2, IPAddress(8, 8, 8, 8));
  dnsPinV4();
  Serial.println("[dns] servers: " + dnsList());
}
// Looks the name up; if that fails, switches to the public servers and tries again.
bool dnsResolve(const char* host) {
  dnsPinV4();
  IPAddress ip;
  int r = WiFi.hostByName(host, ip);   // 1 = found; anything else is lwIP's error code
  if (r == 1 && ip != IPAddress(0, 0, 0, 0)) { dnsFailStreak = 0; return true; }
  Serial.printf("[dns] %s failed (%d) with servers %s\n", host, r, dnsList().c_str());
  dnsSet(0, IPAddress(1, 1, 1, 1));
  dnsSet(1, IPAddress(8, 8, 8, 8));
  dnsSet(2, isV4(routerDns) ? routerDns : IPAddress(9, 9, 9, 9));
  dnsSwapped = true;
  r = WiFi.hostByName(host, ip);
  bool ok = r == 1 && ip != IPAddress(0, 0, 0, 0);
  Serial.printf("[dns] %s with %s: %s\n", host, dnsList().c_str(), ok ? ip.toString().c_str() : (String("failed (") + r + ")").c_str());
  if (ok) dnsFailStreak = 0; else dnsFailStreak++;
  return ok;
}

// ---------- MLB Stats API ----------
const char* API = "https://statsapi.mlb.com/api/v1";

bool httpGetJsonOnce(const String& url, JsonDocument& doc, JsonDocument& filter, String& err) {
  WiFiClientSecure client;
  client.setInsecure();  // public, read-only scores; skips certificate checks
  HTTPClient http;
  http.useHTTP10(true);  // avoids chunked replies so the JSON can be read as a stream
  http.setTimeout(20000);
  if (!http.begin(client, url)) { err = "connection failed"; return false; }
  http.addHeader("Accept", "application/json");
  http.setUserAgent("pnc-scoreboard/1.0");
  int code = http.GET();
  if (code != 200) {
    err = "MLB error " + String(code);
    if (code < 0) {   // no answer at all: say whether the name lookup or the secure connection failed
      IPAddress ip;
      int dns = WiFi.hostByName("statsapi.mlb.com", ip);   // 1 = found; anything else is the lookup's error code
      if (dns == 1) err += String(" ip ") + ip.toString();
      else err += String(" no DNS (") + dns + ")";
      char tlsErr[100] = "";
      client.lastError(tlsErr, sizeof(tlsErr));
      if (tlsErr[0]) err += String(" tls ") + tlsErr;
    }
    Serial.println("[net] " + err);
    http.end(); return false;
  }
  // Download the whole reply first (into PSRAM for big ones), waiting up to 20 s for slow parts,
  // then read it. Reading straight from the connection gave up after 1 s of silence ("IncompleteInput").
  int expected = http.getSize();   // -1 when MLB doesn't say how big it is
  std::vector<char> body;
  if (expected > 0) body.reserve(expected);
  auto* s = http.getStreamPtr();
  uint8_t buf[1024];
  uint32_t last = millis();
  while (s && (http.connected() || s->available())) {
    int n = s->available();
    if (n > 0) {
      n = s->read(buf, n > (int)sizeof(buf) ? (int)sizeof(buf) : n);
      if (n > 0) { body.insert(body.end(), buf, buf + n); last = millis(); }
      if (expected > 0 && (int)body.size() >= expected) break;
    } else {
      if (millis() - last > 20000) break;
      delay(5);
    }
  }
  http.end();
  DeserializationError e = deserializeJson(doc, (const char*)body.data(), body.size(), DeserializationOption::Filter(filter));
  if (e) {
    err = String("data: ") + e.c_str() + " (" + String((int)body.size()) + " of " + String(expected) + " bytes)";
    Serial.println("[net] " + err);
    return false;
  }
  return true;
}

// MLB requests get up to 3 tries when MLB doesn't answer at all (a name lookup or connection
// that fails for a moment), a few seconds apart. Seen on the Verizon IoT network on Dec 23.
bool httpGetJson(const String& url, JsonDocument& doc, JsonDocument& filter, String& err) {
  for (int a = 1; a <= 3; a++) {
    if (!dnsResolve("statsapi.mlb.com")) {
      err = "MLB error -1 no DNS (" + dnsList() + ")";
      Serial.println("[net] " + err);
      if (a == 3) return false;
      vTaskDelay(pdMS_TO_TICKS(2000 * a));
      continue;
    }
    if (httpGetJsonOnce(url, doc, filter, err)) {
      if (a > 1) Serial.printf("[net] worked on try %d\n", a);
      return true;
    }
    if (!err.startsWith("MLB error -") || a == 3) return false;   // MLB answered with an error: don't hammer it
    Serial.printf("[net] try %d didn't connect, trying again\n", a);
    vTaskDelay(pdMS_TO_TICKS(2000 * a));
    doc.clear();
  }
  return false;
}

void scheduleFilter(JsonDocument& f, bool withLinescore) {
  JsonObject g = f["dates"][0]["games"][0].to<JsonObject>();
  g["gamePk"] = true; g["gameDate"] = true; g["officialDate"] = true; g["gameType"] = true;
  g["status"]["abstractGameState"] = true; g["status"]["detailedState"] = true;
  g["venue"]["name"] = true;
  for (const char* side : {"away", "home"}) {
    g["teams"][side]["team"]["id"] = true; g["teams"][side]["team"]["name"] = true; g["teams"][side]["score"] = true;
  }
  if (withLinescore) {
    JsonObject l = g["linescore"].to<JsonObject>();
    l["currentInning"] = true; l["inningState"] = true; l["isTopInning"] = true;
    l["balls"] = true; l["strikes"] = true; l["outs"] = true;
    for (const char* side : {"away", "home"}) { l["teams"][side]["runs"] = true; l["teams"][side]["hits"] = true; l["teams"][side]["errors"] = true; }
    l["offense"]["first"]["id"] = true; l["offense"]["second"]["id"] = true; l["offense"]["third"]["id"] = true;
  }
}

void parseGame(JsonObject g, GameView& v) {
  v = GameView();
  v.valid = true;
  v.gamePk = g["gamePk"] | 0L;
  v.gameType = (const char*)(g["gameType"] | "");
  v.officialDate = (const char*)(g["officialDate"] | "");
  v.start = parseIso(g["gameDate"] | "");
  v.state = (const char*)(g["status"]["abstractGameState"] | "");
  v.detailed = (const char*)(g["status"]["detailedState"] | "");
  v.venue = (const char*)(g["venue"]["name"] | "");
  Side* sides[2] = { &v.away, &v.home };
  const char* keys[2] = { "away", "home" };
  for (int i = 0; i < 2; i++) {
    JsonObject t = g["teams"][keys[i]];
    sides[i]->id = t["team"]["id"] | 0;
    sides[i]->abbr = teamAbbr(sides[i]->id, (const char*)(t["team"]["name"] | ""));
    sides[i]->hasScore = t["score"].is<int>();
    sides[i]->runs = t["score"] | 0;
  }
  JsonObject l = g["linescore"];
  if (!l.isNull()) {
    v.inning = l["currentInning"] | 0;
    v.inningState = (const char*)(l["inningState"] | "");
    v.top = l["isTopInning"] | true;
    v.balls = l["balls"] | 0; v.strikes = l["strikes"] | 0; v.outs = l["outs"] | 0;
    for (int i = 0; i < 2; i++) {
      JsonObject t = l["teams"][keys[i]];
      if (t["runs"].is<int>()) { sides[i]->runs = t["runs"]; sides[i]->hasScore = true; }
      if (t["hits"].is<int>()) sides[i]->hits = t["hits"];
      if (t["errors"].is<int>()) sides[i]->errors = t["errors"];
    }
    JsonObject off = l["offense"];
    v.bases = (off["first"].isNull() ? 0 : 1) | (off["second"].isNull() ? 0 : 2) | (off["third"].isNull() ? 0 : 4);
  }
}

bool isPlayed(GameView& g) { return g.state == "Final" && g.away.hasScore && g.home.hasScore && g.detailed.indexOf("Postponed") < 0 && g.detailed.indexOf("Cancel") < 0; }

// Looks back about 8 months and ahead about 5 for the last result, next game and Opening Day.
bool seasonScan(String& err) {
  time_t t = vnow();
  String from = ymd(t - 240L * 86400), to = ymd(t + 150L * 86400);
  JsonDocument f; scheduleFilter(f, false);
  JsonDocument doc;
  String url = String(API) + "/schedule?sportId=1&teamId=" + TEAM_ID + "&startDate=" + from + "&endDate=" + to;
  if (!httpGetJson(url, doc, f, err)) return false;
  SeasonInfo si; si.valid = true;
  time_t now = vnow();
  for (JsonObject d : doc["dates"].as<JsonArray>()) {
    for (JsonObject g : d["games"].as<JsonArray>()) {
      GameView v; parseGame(g, v);
      if (isPlayed(v)) {
        if (!si.lastFinal.valid || v.start >= si.lastFinal.start) si.lastFinal = v;
        if (v.pir().runs > v.opp().runs && (!si.lastWin.valid || v.start >= si.lastWin.start)) si.lastWin = v;
      } else if (v.state == "Preview" && v.start > now - 3600 && v.detailed.indexOf("Postponed") < 0) {
        if (!si.next.valid || v.start < si.next.start) si.next = v;
        if (v.gameType == "R" && (!si.nextRegular.valid || v.start < si.nextRegular.start)) si.nextRegular = v;
        if (v.gameType == "S" && (!si.nextSpring.valid || v.start < si.nextSpring.start)) si.nextSpring = v;
      }
    }
  }
  xSemaphoreTake(lock, portMAX_DELAY);
  S.season = si; S.version++;
  xSemaphoreGive(lock);
  Serial.printf("[season] last final %s, last win %s, next %s, opening day %s\n",
    si.lastFinal.officialDate.c_str(), si.lastWin.officialDate.c_str(), si.next.officialDate.c_str(), si.nextRegular.officialDate.c_str());
  return true;
}

// Looks for a Pirates home run in plays it hasn't seen yet. Returns the effect to show.
long hrCheckedPk = 0; int hrLastIdx = -1;
Fx checkNewPlays(long gamePk, bool pirHome, bool baselineOnly) {
  JsonDocument f;
  JsonObject p = f["allPlays"][0].to<JsonObject>();
  p["result"]["eventType"] = true; p["result"]["rbi"] = true;
  p["about"]["atBatIndex"] = true; p["about"]["isTopInning"] = true; p["about"]["isComplete"] = true;
  JsonDocument doc; String err;
  String url = String(API) + "/game/" + gamePk + "/playByPlay";
  if (!httpGetJson(url, doc, f, err)) return baselineOnly ? FX_NONE : FX_RUN;
  if (hrCheckedPk != gamePk) { hrCheckedPk = gamePk; hrLastIdx = -1; baselineOnly = true; }
  Fx out = baselineOnly ? FX_NONE : FX_RUN;
  for (JsonObject pl : doc["allPlays"].as<JsonArray>()) {
    int idx = pl["about"]["atBatIndex"] | -1;
    if (idx <= hrLastIdx || !(pl["about"]["isComplete"] | false)) continue;
    hrLastIdx = idx;
    bool pirBat = (pl["about"]["isTopInning"] | true) != pirHome;
    if (!baselineOnly && pirBat && String((const char*)(pl["result"]["eventType"] | "")) == "home_run")
      out = (pl["result"]["rbi"] | 0) >= 4 ? FX_SLAM : FX_HR;
  }
  return out;
}

// Polls today's (and yesterday's, for late games) Pirates games with the live linescore.
GameView prevToday; bool havePrevToday = false;
int hrRecheck = 0;   // polls left to look again for a homer after a Pirates run
uint32_t nearPoll(String& err) {   // returns ms until the next poll
  time_t t = vnow();
  JsonDocument f; scheduleFilter(f, true);
  JsonDocument doc;
  String url = String(API) + "/schedule?sportId=1&teamId=" + TEAM_ID + "&startDate=" + ymd(t - 86400) + "&endDate=" + ymd(t) + "&hydrate=linescore";
  if (!httpGetJson(url, doc, f, err)) return 30000;
  String today = ymd(t);
  GameView live, pre, fin; time_t now = time(nullptr);
  for (JsonObject d : doc["dates"].as<JsonArray>())
    for (JsonObject g : d["games"].as<JsonArray>()) {
      GameView v; parseGame(g, v);
      if (v.state == "Live") { if (!live.valid) live = v; }
      else if (v.officialDate != today) continue;
      else if (v.state == "Preview") { if (!pre.valid || v.start < pre.start) pre = v; }
      else if (v.state == "Final") { if (!fin.valid || v.start > fin.start) fin = v; }
    }
  GameView pick = live.valid ? live : (pre.valid && (!fin.valid || pre.start > fin.start)) ? pre : fin;

  Fx fxr = FX_NONE;
  if (pick.valid && havePrevToday && prevToday.gamePk == pick.gamePk) {
    if (pick.state == "Live" && prevToday.state == "Live" && pick.pir().runs > prevToday.pir().runs) {
      fxr = checkNewPlays(pick.gamePk, pick.pirHome(), false);
      hrRecheck = fxr == FX_RUN ? 2 : 0;
    } else if (pick.state == "Live" && hrRecheck > 0) {
      hrRecheck--;
      Fx again = checkNewPlays(pick.gamePk, pick.pirHome(), false);
      if (again == FX_HR || again == FX_SLAM) { fxr = again; hrRecheck = 0; }
    }
    if (pick.state == "Final" && prevToday.state == "Live" && isPlayed(pick) && pick.pir().runs > pick.opp().runs)
      fxr = FX_WIN;
  } else if (pick.valid && pick.state == "Live") {
    checkNewPlays(pick.gamePk, pick.pirHome(), true);   // remember where the game is, so old homers don't fire
  }
  bool finished = pick.valid && havePrevToday && prevToday.gamePk == pick.gamePk && prevToday.state != "Final" && pick.state == "Final";
  prevToday = pick; havePrevToday = pick.valid;

  xSemaphoreTake(lock, portMAX_DELAY);
  S.today = pick; S.haveToday = pick.valid;
  if (fxr != FX_NONE) S.fxRequest = fxr;
  S.version++;
  xSemaphoreGive(lock);
  if (finished) return 1;   // refresh the season info soon so "last game" updates

  if (pick.state == "Live") return 12000;
  if (pick.state == "Preview" && pick.start - now < 3600) return 30000;
  return 300000;
}

// ---------- Replay ----------
bool loadReplay(long pk, GameView meta, std::vector<Step>& out, String& err) {
  if (!meta.valid || meta.gamePk != pk) {   // look up the teams and date for a game ID typed on the setup page
    JsonDocument f; scheduleFilter(f, false); JsonDocument doc;
    if (!httpGetJson(String(API) + "/schedule?gamePk=" + pk, doc, f, err)) return false;
    JsonObject g = doc["dates"][0]["games"][0];
    if (g.isNull()) { err = "game not found"; return false; }
    parseGame(g, meta);
  }
  JsonDocument f;
  JsonObject p = f["allPlays"][0].to<JsonObject>();
  p["result"]["event"] = true; p["result"]["eventType"] = true; p["result"]["rbi"] = true;
  p["result"]["awayScore"] = true; p["result"]["homeScore"] = true;
  p["about"]["inning"] = true; p["about"]["isTopInning"] = true;
  p["count"]["balls"] = true; p["count"]["strikes"] = true; p["count"]["outs"] = true;
  p["matchup"]["postOnFirst"]["id"] = true; p["matchup"]["postOnSecond"]["id"] = true; p["matchup"]["postOnThird"]["id"] = true;
  JsonObject r = p["runners"][0].to<JsonObject>();
  r["movement"]["start"] = true; r["movement"]["end"] = true; r["movement"]["isOut"] = true; r["details"]["runner"]["id"] = true;
  JsonObject e = p["playEvents"][0].to<JsonObject>();
  e["isPitch"] = true; e["count"]["balls"] = true; e["count"]["strikes"] = true; e["count"]["outs"] = true;
  JsonDocument doc;
  if (!httpGetJson(String(API) + "/game/" + pk + "/playByPlay", doc, f, err)) return false;
  JsonArray plays = doc["allPlays"].as<JsonArray>();
  if (plays.size() < 10) { err = "no plays"; return false; }
  buildSteps(plays, meta.pirHome(), out);
  xSemaphoreTake(lock, portMAX_DELAY); S.replayGame = meta; xSemaphoreGive(lock);
  Serial.printf("[replay] game %ld: %u plays, %u steps\n", pk, (unsigned)plays.size(), (unsigned)out.size());
  return true;
}

uint8_t baseBit(const char* b) {
  if (!b) return 0;
  if (!strcmp(b, "1B")) return 1; if (!strcmp(b, "2B")) return 2; if (!strcmp(b, "3B")) return 4;
  return 0;
}

// Turns MLB's play-by-play into timed steps: each pitch, then the result of each at-bat.
void buildSteps(JsonArray plays, bool pirHome, std::vector<Step>& out) {
  out.clear();
  bool havePost = false;   // newer feeds say who is on base after each play
  for (JsonObject pl : plays) {
    JsonObject m = pl["matchup"];
    if (m["postOnFirst"].is<JsonObject>() || m["postOnSecond"].is<JsonObject>() || m["postOnThird"].is<JsonObject>()) { havePost = true; break; }
  }
  uint8_t bases = 0; int away = 0, home = 0, awayH = 0, homeH = 0; int lastHalf = -1;
  auto mk = [&](uint8_t kind, int inning, bool top, int b, int s, int o, const char* text, uint16_t hold) {
    Step st = {};
    st.kind = kind; st.inning = inning; st.top = top; st.balls = b; st.strikes = s; st.outs = o; st.bases = bases;
    st.away = away; st.home = home; st.awayH = awayH; st.homeH = homeH; st.pirBatting = (top != pirHome); st.holdMs = hold;
    strlcpy(st.text, text ? text : "", sizeof st.text);
    out.push_back(st);
    return &out.back();
  };
  for (JsonObject pl : plays) {
    int inning = pl["about"]["inning"] | 1; bool top = pl["about"]["isTopInning"] | true;
    int half = inning * 2 + (top ? 0 : 1);
    if (half != lastHalf) {
      bases = 0; lastHalf = half;
      String t = String(top ? "Top of the " : "Bottom of the ") + ordinal(inning);
      mk(4, inning, top, 0, 0, 0, t.c_str(), 2200);
    }
    for (JsonObject ev : pl["playEvents"].as<JsonArray>()) {
      if (!(ev["isPitch"] | false)) continue;
      mk(0, inning, top, ev["count"]["balls"] | 0, ev["count"]["strikes"] | 0, ev["count"]["outs"] | 0, "", 1100);
    }
    // who is on base after the play
    uint8_t nb;
    if (havePost) {
      JsonObject m = pl["matchup"];
      nb = (m["postOnFirst"].is<JsonObject>() ? 1 : 0) | (m["postOnSecond"].is<JsonObject>() ? 2 : 0) | (m["postOnThird"].is<JsonObject>() ? 4 : 0);
    } else {
      nb = bases;
      JsonArray rs = pl["runners"].as<JsonArray>();
      for (JsonObject rr : rs) nb &= ~baseBit(rr["movement"]["start"] | (const char*)nullptr);   // everyone who moved left a base
      for (size_t i = 0; i < rs.size(); i++) {                                                    // then put each runner at his last stop
        long id = rs[i]["details"]["runner"]["id"] | 0L; bool later = false;
        for (size_t j = i + 1; j < rs.size(); j++) if ((rs[j]["details"]["runner"]["id"] | 0L) == id) later = true;
        if (later || (rs[i]["movement"]["isOut"] | false)) continue;
        nb |= baseBit(rs[i]["movement"]["end"] | (const char*)nullptr);
      }
    }
    String et = (const char*)(pl["result"]["eventType"] | "");
    int na = pl["result"]["awayScore"] | away, nh = pl["result"]["homeScore"] | home;
    int runs = (na + nh) - (away + home);
    if (et == "single" || et == "double" || et == "triple" || et == "home_run") { if (top) awayH++; else homeH++; }
    away = na; home = nh;
    int outs = pl["count"]["outs"] | 0;
    bases = outs >= 3 ? 0 : nb;
    int rbi = pl["result"]["rbi"] | 0;
    const char* text = pl["result"]["event"] | "";
    uint8_t kind = 1; uint16_t hold = 2600;
    if (et == "home_run") { kind = 2; hold = rbi >= 4 ? 9000 : 6500; if (rbi >= 4) text = "Grand Slam"; }
    else if (runs > 0) { kind = 3; hold = 3800; }
    Step* st = mk(kind, inning, top, pl["count"]["balls"] | 0, pl["count"]["strikes"] | 0, outs, text, hold);
    st->rbi = rbi;
  }
  if (!out.empty()) { Step last = out.back(); last.kind = 5; last.holdMs = 10000; strlcpy(last.text, "Final", sizeof last.text); out.push_back(last); }
}

// Built-in demo for bench tests without Wi-Fi: bottom of the 9th, a walk-off grand slam.
void builtInDemo(std::vector<Step>& out, GameView& g) {
  out.clear();
  g = GameView(); g.valid = true; g.gamePk = 0; g.officialDate = "";
  g.away.id = 112; g.away.abbr = "CHC"; g.home.id = TEAM_ID; g.home.abbr = "PIT";
  struct D { uint8_t kind, b, s, o, bases, away, home; const char* text; uint16_t hold; };
  const D d[] = {
    {4,0,0,0,0,3,0,"Bottom of the 9th",2200},
    {0,1,0,0,0,3,0,"",1100},{0,1,1,0,0,3,0,"",1100},{1,1,1,0,1,3,0,"Single",2600},
    {0,0,1,0,1,3,0,"",1100},{1,0,1,1,1,3,0,"Strikeout",2600},
    {0,1,0,1,1,3,0,"",1100},{0,2,0,1,1,3,0,"",1100},{0,3,0,1,1,3,0,"",1100},{1,3,0,1,3,3,0,"Walk",2600},
    {0,0,1,1,3,3,0,"",1100},{1,0,1,1,7,3,0,"Single",2600},
    {0,1,0,1,7,3,0,"",1100},{0,1,1,1,7,3,0,"",1100},{0,2,1,1,7,3,0,"",1100},
    {2,2,1,1,0,3,4,"Grand Slam",9000},
  };
  int awayH = 9, homeH = 5;
  for (auto& x : d) {
    Step st = {}; st.kind = x.kind; st.inning = 9; st.top = false; st.balls = x.b; st.strikes = x.s; st.outs = x.o;
    st.bases = x.bases; st.away = x.away; st.home = x.home; st.pirBatting = true; st.holdMs = x.hold; st.rbi = x.kind == 2 ? 4 : 0;
    if (x.kind == 1 && strcmp(x.text, "Single") == 0) homeH++;
    if (x.kind == 2) homeH++;
    st.awayH = awayH; st.homeH = homeH;
    strlcpy(st.text, x.text, sizeof st.text); out.push_back(st);
  }
  Step last = out.back(); last.kind = 5; last.holdMs = 10000; strlcpy(last.text, "Final", sizeof last.text); out.push_back(last);
}

// ---------- Firmware updates over Wi-Fi ----------
// Two ways in. Both write into the spare app slot and only switch to it if the whole file checks out:
//   1. Upload a .bin on the phone page (Maintenance, needs the PIN).
//   2. Every 6 hours the board reads <update link>version.txt. If the number there is higher than
//      FW_VERSION, it downloads <update link>firmware.bin and installs it (never during a game).
// A new version starts "on trial". It has 12 minutes to get on Wi-Fi with its phone page running
// (and reach the update link, if one is set). If it doesn't, or if it crashes and restarts first,
// the chip goes back to the version that was running before.

const char OTA_MARKER[] = "<PNCSB-OTA-v1>";   // every firmware that can update itself carries this text

extern "C" bool verifyRollbackLater() { return true; }   // this sketch decides when a new version is good

#include "update_ca.h"

struct FwWriter {
  String err; size_t total = 0, got = 0, headN = 0; uint8_t head[48];
  bool begun = false, failed = false, marked = false; int markPos = 0;
  void reset(size_t expected) { err = ""; total = expected; got = headN = 0; begun = failed = marked = false; markPos = 0; }
  bool fail(const String& e) {
    if (!failed) { err = e; failed = true; if (begun) Update.abort(); Serial.println("[ota] " + e); }
    return false;
  }
  void scan(const uint8_t* d, size_t n) {   // looks for OTA_MARKER anywhere in the file
    const int mlen = sizeof(OTA_MARKER) - 1;
    for (size_t i = 0; i < n && !marked; i++) {
      if (d[i] == (uint8_t)OTA_MARKER[markPos]) { if (++markPos == mlen) marked = true; }
      else markPos = d[i] == (uint8_t)OTA_MARKER[0] ? 1 : 0;
    }
  }
  bool write(const uint8_t* d, size_t n) {
    if (failed) return false;
    scan(d, n); got += n;
    if (!begun) {
      size_t take = min(n, sizeof(head) - headN);
      memcpy(head + headN, d, take); headN += take; d += take; n -= take;
      if (headN < sizeof(head)) return true;
      // An ESP-IDF app: starts with E9, chip id 9 (ESP32-S3) at byte 12, app description magic at byte 32
      if (head[0] != 0xE9) return fail("That isn't a firmware file");
      if ((head[12] | (head[13] << 8)) != 9) return fail("That firmware is for a different chip");
      if (!(head[32] == 0x32 && head[33] == 0x54 && head[34] == 0xCD && head[35] == 0xAB))
        return fail("Wrong .bin: use pnc_scoreboard.ino.bin, not the bootloader or merged one");
      if (!Update.begin(total ? total : UPDATE_SIZE_UNKNOWN, U_FLASH)) return fail(String("No room: ") + Update.errorString());
      begun = true;
      if (Update.write(head, headN) != headN) return fail(String("Write failed: ") + Update.errorString());
    }
    if (n && Update.write((uint8_t*)d, n) != n) return fail(String("Write failed: ") + Update.errorString());
    return true;
  }
  bool end() {
    if (failed) return false;
    if (!begun) return fail("File too short");
    if (!marked) return fail("Refused: that firmware can't update itself over Wi-Fi, so it would lock you out");
    if (!Update.end(true)) return fail(String("Check failed: ") + Update.errorString());
    return true;
  }
};

bool otaTrial = false;              // this version was just installed and hasn't proven itself yet
esp_timer_handle_t trialTimer = nullptr;
int badVersion = 0;                 // a version that was rolled back; automatic updates skip it
String otaBootMsg;

void trialTimeout(void*) {
  if (!otaTrial) return;
  Serial.println("[ota] the new version never got healthy; going back to the previous one");
  esp_ota_mark_app_invalid_rollback_and_reboot();
}

void otaBootCheck() {   // early in setup()
  const esp_partition_t* run = esp_ota_get_running_partition();
  esp_ota_img_states_t st;
  prefs.begin("pncota", false);
  String trialPart = prefs.getString("trialpart", "");
  int trialVer = prefs.getInt("trialver", 0);
  badVersion = prefs.getInt("badver", 0);
  if (run && esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
    otaTrial = true;
    esp_timer_create_args_t a = {}; a.callback = trialTimeout; a.name = "otatrial";
    if (esp_timer_create(&a, &trialTimer) == ESP_OK) esp_timer_start_once(trialTimer, 12ULL * 60 * 1000000);
    otaBootMsg = "New version installed, checking itself";
  } else if (trialPart.length() && run && trialPart != run->label) {   // we tried another slot and came back here
    if (trialVer > 0) { badVersion = trialVer; prefs.putInt("badver", badVersion); }
    otaBootMsg = trialVer > 0 ? "Version " + String(trialVer) + " didn't start right, so it went back to " + String(FW_VERSION)
                              : String("The uploaded file didn't start right, so it went back to version ") + FW_VERSION;
    prefs.remove("trialpart"); prefs.remove("trialver");
  } else if (trialPart.length()) { prefs.remove("trialpart"); prefs.remove("trialver"); }
  prefs.end();
  Serial.printf("[ota] version %d (%s) running from %s%s\n", FW_VERSION, FW_DATE, run ? run->label : "?", otaTrial ? ", on trial" : "");
  if (otaBootMsg.length()) Serial.println("[ota] " + otaBootMsg);
}

void otaArmTrial(int newVer) {   // after a good write, before restarting into it
  const esp_partition_t* next = esp_ota_get_boot_partition();
  prefs.begin("pncota", false);
  prefs.putString("trialpart", next ? next->label : "");
  prefs.putInt("trialver", newVer);
  prefs.end();
}

void setUpdMsg(const String& m) {
  xSemaphoreTake(lock, portMAX_DELAY); S.updMsg = m; xSemaphoreGive(lock);
  Serial.println("[ota] " + m);
}

void otaMarkGood() {
  if (!otaTrial) return;
  esp_ota_mark_app_valid_cancel_rollback();
  otaTrial = false;
  if (trialTimer) esp_timer_stop(trialTimer);
  prefs.begin("pncota", false);
  prefs.remove("trialpart"); prefs.remove("trialver");
  if (prefs.getInt("badver", 0) <= FW_VERSION) { prefs.remove("badver"); badVersion = 0; }
  prefs.end();
  setUpdMsg(String("Running version ") + FW_VERSION + ", installed and checked");
}

// Reads one line (up to \n) from the connection, waiting up to `ms` for slow parts.
bool updReadLine(WiFiClientSecure& c, String& line, uint32_t ms) {
  line = "";
  uint32_t last = millis();
  while (true) {
    while (c.available()) {
      char ch = (char)c.read();
      if (ch == '\n') { line.trim(); return true; }
      if (line.length() < 4096) line += ch;
      last = millis();
    }
    if (!c.connected() && !c.available()) return line.length() > 0;
    if (millis() - last > ms) return false;
    delay(2);
  }
}

// "https://host[:port]/path" -> parts. Only https is allowed.
bool updSplitUrl(const String& url, String& host, uint16_t& port, String& path) {
  if (!url.startsWith("https://")) return false;
  int s = url.indexOf('/', 8);
  String hp = s < 0 ? url.substring(8) : url.substring(8, s);
  path = s < 0 ? String("/") : url.substring(s);
  int c = hp.indexOf(':');
  host = c < 0 ? hp : hp.substring(0, c);
  port = c < 0 ? 443 : (uint16_t)hp.substring(c + 1).toInt();
  return host.length() > 0 && port > 0;
}

// GET from the update link with real certificate checks, following redirects ourselves (GitHub
// sends github.com -> release-assets.githubusercontent.com), with a fresh secure connection for
// each hop. Either returns a small text body, or streams the file into the firmware writer.
// Every hop prints an [upd] line in the Serial Monitor; failures name the hop, host and reason.
int updGet(const String& url0, String* body, FwWriter* fw, String& err) {
  String url = url0;
  for (int hop = 1; hop <= 5; hop++) {
    String host, path; uint16_t port;
    if (!updSplitUrl(url, host, port, path)) { err = "bad link (must start with https://)"; return -1; }
    String where = host + " (step " + String(hop) + ")";
    if (!timeOk()) { err = where + ": the clock isn't set yet, so certificates can't be checked"; return -1; }
    WiFiClientSecure client;
    client.setCACert(UPDATE_CA);
    client.setHandshakeTimeout(30);
    uint32_t t0 = millis();
    Serial.printf("[upd] step %d: %s, free heap %u, largest block %u\n", hop, host.c_str(),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    bool conn = false;
    for (int a = 1; a <= 3 && !conn; a++) {   // a name lookup can fail for a moment: try up to 3 times
      if (!dnsResolve(host.c_str())) { if (a < 3) delay(2000 * a); continue; }
      conn = client.connect(host.c_str(), port, 20000);
      if (!conn && a < 3) { Serial.printf("[upd] step %d: %s try %d didn't connect, trying again\n", hop, host.c_str(), a); delay(2000 * a); }
    }
    if (!conn) {
      char tls[120] = ""; int e = client.lastError(tls, sizeof tls);
      IPAddress ip; int dnsr = WiFi.hostByName(host.c_str(), ip);   // 1 = found
      bool dns = dnsr == 1;
      String why = !dns ? String("name lookup failed (") + dnsr + ", DNS " + dnsList() + ")" : e ? String(tls) + " (" + String(e) + ")" : String("no answer from ") + ip.toString();
      err = where + ": " + why;
      Serial.printf("[upd] step %d: %s connect FAILED after %u ms: %s\n", hop, host.c_str(), (unsigned)(millis() - t0), why.c_str());
      return -1;
    }
    client.print(String("GET ") + path + " HTTP/1.0\r\nHost: " + host + "\r\nUser-Agent: pnc-scoreboard/" FW_VERSION_STR
                 "\r\nAccept: */*\r\nConnection: close\r\n\r\n");
    String line;
    if (!updReadLine(client, line, 20000)) { err = where + ": no reply"; client.stop(); Serial.println("[upd] " + err); return -2; }
    int code = 0;
    { int sp = line.indexOf(' '); if (line.startsWith("HTTP/") && sp > 0) code = line.substring(sp + 1, sp + 4).toInt(); }
    String location; long len = -1;
    while (updReadLine(client, line, 20000) && line.length()) {
      int c = line.indexOf(':'); if (c <= 0) continue;
      String k = line.substring(0, c); k.toLowerCase();
      String v = line.substring(c + 1); v.trim();
      if (k == "location") location = v;
      else if (k == "content-length") len = v.toInt();
    }
    Serial.printf("[upd] step %d: %s answered %d after %u ms%s\n", hop, host.c_str(), code, (unsigned)(millis() - t0),
                  location.length() ? ", redirect" : "");
    if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
      client.stop();
      if (!location.length()) { err = where + ": redirect without a link"; return -3; }
      if (location.startsWith("/")) location = "https://" + host + (port != 443 ? ":" + String(port) : String("")) + location;
      if (!location.startsWith("https://")) { err = where + ": redirect to a non-https link"; return -3; }
      url = location;
      continue;
    }
    if (code != 200) {
      client.stop();
      err = where + " answered " + String(code) + (code == 404 ? " (not found: check the release has the file)" : "");
      return code > 0 ? code : -4;
    }
    if (body) {   // small text file
      *body = "";
      uint32_t last = millis();
      while ((client.connected() || client.available()) && body->length() < 256 && (len < 0 || (long)body->length() < len)) {
        if (client.available()) { *body += (char)client.read(); last = millis(); }
        else if (millis() - last > 20000) break;
        else delay(2);
      }
      client.stop();
      return 200;
    }
    fw->reset(len > 0 ? (size_t)len : 0);
    static uint8_t buf[2048];
    uint32_t last = millis(); size_t got = 0; int lastPct = -1;
    while (client.connected() || client.available()) {
      int n = client.available();
      if (n > 0) {
        n = client.read(buf, n > (int)sizeof buf ? (int)sizeof buf : n);
        if (n <= 0) continue;
        if (!fw->write(buf, n)) break;
        got += n; last = millis();
        if (len > 0) {
          int pct = (int)((uint64_t)got * 100 / len);
          if (pct != lastPct) { lastPct = pct; xSemaphoreTake(lock, portMAX_DELAY); S.updPct = pct; xSemaphoreGive(lock); }
          if ((long)got >= len) break;
        }
      } else {
        if (millis() - last > 30000) { fw->fail("Download stalled"); break; }
        delay(5);
      }
    }
    client.stop();
    Serial.printf("[upd] downloaded %u of %ld bytes\n", (unsigned)got, len);
    if (!fw->failed && len > 0 && (long)got < len) fw->fail("Download cut off");
    return 200;
  }
  err = "too many redirects";
  return -5;
}

volatile bool gameBusy = false;   // set by the loop: a live game, a replay or an effect is on

// how: 0 = scheduled, 1 = "Check now" (install only if newer), 2 = install from the link even if same
void updateCheck(int how) {
  String base; bool autoOn;
  xSemaphoreTake(lock, portMAX_DELAY); base = S.updBase; autoOn = S.autoUpd; xSemaphoreGive(lock);
  base.trim();
  if (!base.length()) { setUpdMsg("No update link set"); return; }
  if (!base.endsWith("/")) base += "/";
  String body, err;
  int code = updGet(base + "version.txt", &body, nullptr, err);
  xSemaphoreTake(lock, portMAX_DELAY);
  if (code > 0) S.updServerOk = true;
  S.lastCheck = time(nullptr);
  xSemaphoreGive(lock);
  if (code != 200) { setUpdMsg("Couldn't check: " + err); return; }
  body.trim();
  int remote = body.toInt();
  xSemaphoreTake(lock, portMAX_DELAY); S.updRemote = remote; xSemaphoreGive(lock);
  if (remote <= 0) { setUpdMsg("version.txt should hold just a number, like 2"); return; }
  bool newer = remote > FW_VERSION;
  if (how == 0) {
    if (!newer) { setUpdMsg(String("Up to date (version ") + FW_VERSION + ")"); return; }
    if (!autoOn) { setUpdMsg("Version " + String(remote) + " is ready. Automatic updates are off"); return; }
    if (remote == badVersion) { setUpdMsg("Skipped version " + String(remote) + ": it didn't start right last time"); return; }
  } else if (how == 1 && !newer) { setUpdMsg(String("Up to date (version ") + FW_VERSION + ")"); return; }

  xSemaphoreTake(lock, portMAX_DELAY);
  bool busy = S.updBusy; if (!busy) { S.updBusy = true; S.updPct = 0; }
  xSemaphoreGive(lock);
  if (busy) { setUpdMsg("Another install is running"); return; }
  setUpdMsg("Downloading version " + String(remote) + "...");
  FwWriter fw;
  code = updGet(base + "firmware.bin", nullptr, &fw, err);
  bool ok = code == 200 && fw.end();
  if (!ok) {
    xSemaphoreTake(lock, portMAX_DELAY); S.updBusy = false; xSemaphoreGive(lock);
    setUpdMsg("Update failed: " + (code == 200 ? fw.err : err) + ". Nothing changed");
    return;
  }
  otaArmTrial(remote);
  setUpdMsg("Installed version " + String(remote) + ", restarting");
  delay(1500);
  ESP.restart();
}

// If lookups keep failing even with the public servers: reconnect the Wi-Fi after 3 failures in
// a row, and restart after 6 (only when no game, replay or show is on, and never while a new
// version is on trial, since a restart then would undo it).
void dnsSelfHeal() {
  static int reconnects = 0;
  dnsPinV4();
  if (dnsFailStreak >= 6 && !gameBusy && !otaTrial) {
    Serial.println("[dns] lookups still failing after a Wi-Fi reconnect; restarting");
    delay(500); ESP.restart();
  }
  if (dnsFailStreak >= 3 && dnsFailStreak < 6 && reconnects < dnsFailStreak / 3) {
    reconnects++;
    Serial.println("[dns] lookups keep failing; reconnecting the Wi-Fi");
    WiFi.disconnect(false, false);
    delay(500);
    WiFi.reconnect();
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) delay(200);
    Serial.printf("[dns] Wi-Fi %s, servers %s\n", WiFi.status() == WL_CONNECTED ? "back" : "still down", dnsList().c_str());
  }
  if (dnsFailStreak == 0) reconnects = 0;
}

// ---------- Network task (runs on core 0 so the LEDs never freeze) ----------
void netTask(void*) {
  uint32_t nextNear = 0, nextSeason = 0;
  for (;;) {
    if (WiFi.status() != WL_CONNECTED || !timeOk()) {
      xSemaphoreTake(lock, portMAX_DELAY);
      if (S.replayWanted) { S.replayWanted = false; S.replayFailed = true; }   // no internet: play the built-in demo
      xSemaphoreGive(lock);
      vTaskDelay(pdMS_TO_TICKS(1000)); continue;
    }
    dnsSelfHeal();
    uint32_t now = millis();
    String err;
    if ((int32_t)(now - nextSeason) >= 0) {
      bool ok = seasonScan(err);
      nextSeason = now + (ok ? 3UL * 3600 * 1000 : 60000);
      if (ok) { xSemaphoreTake(lock, portMAX_DELAY); S.lastOkAt = time(nullptr); xSemaphoreGive(lock); }
    }
    if ((int32_t)(now - nextNear) >= 0) {
      String nerr;
      uint32_t wait = nearPoll(nerr);
      if (wait == 1) { nextSeason = millis() + 60000; wait = 60000; }
      nextNear = millis() + wait;
      if (nerr.length()) err = nerr;
      else { xSemaphoreTake(lock, portMAX_DELAY); S.lastOkAt = time(nullptr); xSemaphoreGive(lock); }
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    S.netError = err;
    if (err.length()) S.version++;
    bool want = S.replayWanted; GameView lw = S.season.lastWin.valid ? S.season.lastWin : S.season.lastFinal;
    xSemaphoreGive(lock);

    if (want) {
      static long cachedPk = 0; static std::vector<Step> cachedSteps; static GameView cachedGame;
      long pk = replayPkSetting ? replayPkSetting : lw.gamePk;
      std::vector<Step> steps; String rerr;
      bool ok;
      if (pk && pk == cachedPk && !cachedSteps.empty()) {
        steps = cachedSteps; ok = true;
        xSemaphoreTake(lock, portMAX_DELAY); S.replayGame = cachedGame; xSemaphoreGive(lock);
        Serial.printf("[replay] game %ld from memory\n", pk);
      } else {
        ok = pk && loadReplay(pk, lw, steps, rerr);
        if (ok) {
          cachedPk = pk; cachedSteps = steps;
          xSemaphoreTake(lock, portMAX_DELAY); cachedGame = S.replayGame; xSemaphoreGive(lock);
        }
      }
      if (!ok) Serial.println("[replay] couldn't load (" + rerr + "), using the built-in demo");
      xSemaphoreTake(lock, portMAX_DELAY);
      S.replayWanted = false;
      if (ok) { S.steps.swap(steps); S.replayReady = true; } else S.replayFailed = true;
      xSemaphoreGive(lock);
    }

    // firmware updates: soon after start (sooner while a new version is on trial), then every 6 hours
    static uint32_t nextUpd = 0;
    if (!nextUpd) nextUpd = millis() + (otaTrial ? 15000 : 180000);
    xSemaphoreTake(lock, portMAX_DELAY); int req = S.updRequest; S.updRequest = 0; xSemaphoreGive(lock);
    if (req || (int32_t)(millis() - nextUpd) >= 0) {
      if (!req && gameBusy && !otaTrial) nextUpd = millis() + 10UL * 60 * 1000;   // not during a game or a show
      else { updateCheck(req); nextUpd = millis() + 6UL * 3600 * 1000; }
    }
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}

// ---------- LEDs ----------
// Strip zones: [0, SKY_LEN) is the row behind the skyline, then an optional top row,
// then anything left over (OTHER) gets a soft gold glow during fireworks.
const int SKY_LEN  = (SKY_N > 0 && SKY_N < STRIP_N) ? SKY_N : STRIP_N;
const int TOP_A    = SKY_LEN;
const int TOP_LEN  = constrain(TOP_N, 0, STRIP_N - SKY_LEN);
const int OTHER_A  = TOP_A + TOP_LEN;
const int OTHER_LEN = STRIP_N - OTHER_A;

// Fireworks: each shell is a rising spark, a white pop, then a colored burst that
// spreads a few LEDs and crackles out. Pittsburgh gold most of the time.
struct Shell { bool live = false; uint16_t pos; uint8_t size; CRGB col; uint32_t t0; };
Shell shells[10];
uint32_t nextShellAt = 0;

void fwReset() { for (auto& sh : shells) sh.live = false; nextShellAt = 0; }

void fwLaunch(bool big) {
  static const CRGB cols[] = { CRGB(255,170,0), CRGB::White, CRGB(255,30,10), CRGB(30,255,50),
                               CRGB(40,90,255), CRGB(190,40,255), CRGB(255,90,0) };
  for (auto& sh : shells) if (!sh.live) {
    sh.live = true; sh.t0 = millis(); sh.pos = random16(1000);
    sh.size = big ? 2 + random8(2) : 1 + random8(2);
    sh.col = random8() < 120 ? CRGB(255, 170, 0) : cols[random8(sizeof(cols) / sizeof(cols[0]))];
    return;
  }
}

// light LED k (counted along a zone) by adding a color
void fwAdd(int a, int len, int k, CRGB c) { if (len > 0 && k >= 0 && k < len) strip[a + k] += c; }

// one frame. gapMin/gapMax: ms between launches; big: finale-sized bursts
void fwFrame(uint32_t now, uint16_t gapMin, uint16_t gapMax, bool big, bool launching) {
  fadeToBlackBy(strip, SKY_LEN, 80);
  if (TOP_LEN) fadeToBlackBy(strip + TOP_A, TOP_LEN, 80);
  if (launching && now >= nextShellAt) { fwLaunch(big); nextShellAt = now + random16(gapMin, gapMax + 1); }
  for (auto& sh : shells) {
    if (!sh.live) continue;
    uint32_t a = now - sh.t0;
    if (a > 1500) { sh.live = false; continue; }
    // where the burst lands: the top row if there is one (it runs back the other way), else the skyline row
    int burstA = TOP_LEN ? TOP_A : 0, burstLen = TOP_LEN ? TOP_LEN : SKY_LEN;
    int bc = TOP_LEN ? (999 - sh.pos) * (TOP_LEN - 1) / 999 : sh.pos * (SKY_LEN - 1) / 999;
    int sc = sh.pos * (SKY_LEN - 1) / 999;
    if (a < 260) {                       // rising spark low behind the city
      fwAdd(0, SKY_LEN, sc, CRGB(90, 60, 20));
    } else if (a < 420) {                // the pop
      fwAdd(burstA, burstLen, bc, CRGB::White);
      CRGB c = sh.col; c.nscale8(160);
      fwAdd(burstA, burstLen, bc - 1, c); fwAdd(burstA, burstLen, bc + 1, c);
    } else {                             // spreading, fading, crackling
      uint32_t e = a - 420;
      int r = 1 + (int)(e * sh.size / 350); if (r > sh.size) r = sh.size;
      uint8_t v = e >= 1080 ? 0 : 255 - e * 255 / 1080;
      for (int k = -r; k <= r; k++) {
        CRGB c = sh.col; c.nscale8_video(scale8(v, k == 0 ? 255 : 210));
        if (e > 500 && random8() < 70) c = CRGB(v, v, v / 2);     // crackle
        fwAdd(burstA, burstLen, bc + k, c);
        if (TOP_LEN) { CRGB g = c; g.nscale8(60); fwAdd(0, SKY_LEN, sc + k, g); }   // glow on the city below
      }
    }
  }
  if (OTHER_LEN) {                       // leftover LEDs: soft flickering gold
    for (int i = OTHER_A; i < STRIP_N; i++) strip[i] = CRGB(255, 150, 20);
    nscale8_video(strip + OTHER_A, OTHER_LEN, 60 + random8(50));
  }
}

void startFx(Fx f) {
  fx = f; fxStart = millis();
  fxLen = f == FX_RUN ? 2500 : f == FX_HR ? 7000 : f == FX_SLAM ? 11000 : f == FX_WIN ? 25000 : f == FX_HELLO ? 2500 : 0;
  fwReset();
  if (f == FX_RUN || f == FX_HR || f == FX_SLAM) homeFlashUntil = millis() + 2500;
  Serial.printf("[fx] %d\n", (int)f);
}

void renderLeds() {
  uint32_t now = millis();
  bool gameOn = mode == M_LIVE || replaying;
  if (quietNow() && !gameOn && fx == FX_NONE) {
    fill_solid(strip, STRIP_N, CRGB::Black); fill_solid(bases, BASE_N, CRGB::Black); FastLED.show(); return;
  }
  const CRGB gold(255, 170, 0);
  uint32_t t = now - fxStart;
  if (fx != FX_NONE && t > fxLen) fx = FX_NONE;

  switch (fx) {
    case FX_HELLO: {   // gold wipe at startup
      int n = (int)(t * STRIP_N / 1500);
      for (int i = 0; i < STRIP_N; i++) strip[i] = i < n ? gold : CRGB::Black;
      if (t > 1800) fadeToBlackBy(strip, STRIP_N, (t - 1800) / 3);
      break;
    }
    case FX_RUN: {     // two gold pulses
      uint8_t v = sin8((t * 256 / 1250) % 256 - 64);
      fill_solid(strip, STRIP_N, gold); nscale8_video(strip, STRIP_N, v);
      break;
    }
    case FX_HR: {      // gold comets across the skyline, then fireworks
      if (t < 1800) {
        fadeToBlackBy(strip, STRIP_N, 60);
        int head = (t / 12) % STRIP_N;
        for (int k = 0; k < 3; k++) strip[(head + k * STRIP_N / 3) % STRIP_N] = gold;
      } else {
        fwFrame(now, 350, 700, false, t < fxLen - 1600);
      }
      break;
    }
    case FX_SLAM: {    // black and gold chase, then a bigger fireworks burst
      if (t < 4000) {
        int off = (t / 90) % 6;
        for (int i = 0; i < STRIP_N; i++) strip[i] = ((i + off) % 6) < 3 ? gold : CRGB::Black;
      } else {
        fwFrame(now, 180, 450, t > 8000, t < fxLen - 1600);
      }
      break;
    }
    case FX_WIN: {     // post-game fireworks show: steady shells, then a finale
      if (t < 18000)      fwFrame(now, 450, 1100, false, true);
      else if (t < 22500) fwFrame(now, 90, 220, true, true);       // finale
      else                fwFrame(now, 0, 0, false, false);        // let the last ones fade
      break;
    }
    default: {
      if (gameOn) {   // warm "stadium lights", breathing slowly
        uint8_t v = 90 + scale8(sin8(now / 24), 40);
        fill_solid(strip, STRIP_N, CRGB(255, 190, 90)); nscale8_video(strip, STRIP_N, v);
      } else {        // night sky over the skyline with gold twinkles
        fadeToBlackBy(strip, STRIP_N, 8);
        for (int i = 0; i < STRIP_N; i++) if (strip[i].getAverageLight() < 8) strip[i] = CRGB(0, 0, 14);
        if (random8() < 6) strip[random16(STRIP_N)] = CRGB(140, 90, 0);
      }
    }
  }

  // Bases: gold when a runner is on. Home lights white during a game and flashes on runs.
  uint8_t b = gameOn && view.inningState != "Middle" && view.inningState != "End" ? view.bases : 0;
  bases[LED_1B] = (b & 1) ? gold : CRGB::Black;
  bases[LED_2B] = (b & 2) ? gold : CRGB::Black;
  bases[LED_3B] = (b & 4) ? gold : CRGB::Black;
  if (LED_HOME >= 0) {
    if (now < homeFlashUntil) bases[LED_HOME] = ((now / 150) & 1) ? gold : CRGB::Black;
    else bases[LED_HOME] = gameOn ? CRGB(60, 60, 60) : CRGB::Black;
  }
  if (fx == FX_WIN) for (int i = 0; i < BASE_N; i++) bases[i] = ((now / 200 + i) & 1) ? gold : CRGB::Black;
  FastLED.show();
}

// ---------- Replay player ----------
void applyStep(const Step& s) {
  view = rgame;
  view.inning = s.inning; view.top = s.top; view.inningState = s.top ? "Top" : "Bottom";
  view.balls = s.balls; view.strikes = s.strikes; view.outs = s.outs; view.bases = s.bases;
  view.away.runs = s.away; view.home.runs = s.home; view.away.hasScore = view.home.hasScore = true;
  view.away.hits = s.awayH; view.home.hits = s.homeH; view.away.errors = view.home.errors = -1;
  if (s.kind != 0) view.lastEvent = s.text;
  if (s.kind == 2 && s.pirBatting) startFx(s.rbi >= 4 ? FX_SLAM : FX_HR);
  if (s.kind == 3 && s.pirBatting) startFx(FX_RUN);
  if (s.kind == 5) {
    bool pirWon = rgame.pirHome() ? s.home > s.away : s.away > s.home;
    if (pirWon) startFx(FX_WIN);
    view.lastEvent = pirWon ? "Pirates win!" : "Final";
  }
  needRedraw = true;
}
void startReplay(std::vector<Step>& steps, GameView& g) {
  rsteps.swap(steps); rgame = g; rIdx = 0; rStepAt = millis(); replaying = true; mode = M_REPLAY;
  Serial.printf("[replay] start, %u steps\n", (unsigned)rsteps.size());
  applyStep(rsteps[0]);
}
void stopReplay() { replaying = false; lastReplayEnd = millis(); rsteps.clear(); needRedraw = true; }
void tickReplay() {
  if (!replaying) return;
  if (millis() - rStepAt < rsteps[rIdx].holdMs) return;
  if (++rIdx >= rsteps.size()) { Serial.println("[replay] done"); stopReplay(); return; }
  rStepAt = millis();
  String keep = view.lastEvent;
  applyStep(rsteps[rIdx]);
  if (rsteps[rIdx].kind == 0) view.lastEvent = keep;   // keep the last play's text up while pitches go by
}
void requestReplay() {
  xSemaphoreTake(lock, portMAX_DELAY); S.replayWanted = true; xSemaphoreGive(lock);
  Serial.println("[replay] loading...");
}

// ---------- Mode ----------
void chooseMode() {
  if (replaying) {
    if (S.haveToday && S.today.state == "Live") stopReplay();   // a real game beats a replay
    else return;
  }
  Mode old = mode;
  if (S.haveToday) {
    view = S.today;
    if (view.state == "Live") mode = M_LIVE;
    else if (view.detailed.indexOf("Postponed") >= 0 || view.detailed.indexOf("Cancel") >= 0) mode = M_POSTPONED;
    else if (view.state == "Preview") mode = M_PREGAME;
    else mode = M_FINAL;
  } else if (season.valid) {
    bool soon = season.next.valid && dayNum(season.next.officialDate) - dayNum(todayStr()) <= 7;
    mode = soon ? M_IDLE : M_OFFSEASON;
  } else mode = M_NODATA;
  if (mode != old) needRedraw = true;
}

// ---------- Serial commands for bench tests ----------
void handleSerial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') { line += c; continue; }
    line.trim(); if (!line.length()) continue;
    String cmd = line; line = "";
    Serial.println("> " + cmd);
    if (cmd == "help") {
      Serial.println("replay | demo | stop | hr | slam | run | win | fireworks | sky | leds | status");
      Serial.println("date YYYY-MM-DD (pretend it's that day) | date off | bright N | setup (Wi-Fi page)");
      Serial.println("ip (phone page address) | update (check the update link now) | good (keep a new version now)");
    } else if (cmd == "replay") requestReplay();
    else if (cmd == "demo") { std::vector<Step> s; GameView g; builtInDemo(s, g); startReplay(s, g); }
    else if (cmd == "stop") stopReplay();
    else if (cmd == "hr") startFx(FX_HR);
    else if (cmd == "slam") startFx(FX_SLAM);
    else if (cmd == "run") startFx(FX_RUN);
    else if (cmd == "win" || cmd == "fireworks") startFx(FX_WIN);
    else if (cmd == "sky") {    // shows which LEDs are the skyline row (gold) and the top row (white)
      fill_solid(strip, STRIP_N, CRGB::Black); fill_solid(strip, SKY_LEN, CRGB(255,170,0));
      if (TOP_LEN) fill_solid(strip + TOP_A, TOP_LEN, CRGB::White);
      FastLED.show(); Serial.printf("skyline row %d LEDs, top row %d, other %d\n", SKY_LEN, TOP_LEN, OTHER_LEN); delay(4000);
    }
    else if (cmd == "leds") {   // each base in turn, then the strip in thirds
      for (int i = 0; i < BASE_N; i++) { fill_solid(bases, BASE_N, CRGB::Black); bases[i] = CRGB::Gold; FastLED.show(); Serial.printf("base LED %d\n", i); delay(800); }
      for (int k = 0; k < 3; k++) { fill_solid(strip, STRIP_N, CRGB::Black); for (int i = k * STRIP_N / 3; i < (k + 1) * STRIP_N / 3; i++) strip[i] = CRGB::White; FastLED.show(); delay(800); }
    }
    else if (cmd.startsWith("date")) {
      String d = cmd.substring(4); d.trim();
      testDate = (d == "off" || dayNum(d) < 0) ? "" : d; saveSettings(); applyTestDate();
      Serial.println("Today is now " + todayStr() + (testDate.length() ? " (test date)" : ""));
      ESP.restart();   // simplest way to reload everything for the new date
    }
    else if (cmd.startsWith("bright")) { brightPct = constrain(cmd.substring(6).toInt(), 5, 100); FastLED.setBrightness(brightPct * 255 / 100); saveSettings(); }
    else if (cmd == "ip") Serial.printf("Phone page: http://%s.local or http://%s  (PIN %s)\n", HOSTNAME, WiFi.localIP().toString().c_str(), adminPin.c_str());
    else if (cmd == "update") { xSemaphoreTake(lock, portMAX_DELAY); S.updRequest = 1; xSemaphoreGive(lock); }
    else if (cmd == "good") otaMarkGood();
    else if (cmd == "setup") { prefs.begin("pncboard", false); prefs.putBool("portal", true); prefs.end(); ESP.restart(); }
    else if (cmd == "status") {
      Serial.printf("firmware %d (%s)%s, update: %s\n", FW_VERSION, FW_DATE, otaTrial ? " on trial" : "", S.updMsg.c_str());
      Serial.println("dns servers: " + dnsList());
      Serial.printf("mode %d, today %s, wifi %s, heap %u, psram free %u\n", (int)mode, todayStr().c_str(),
        WiFi.status() == WL_CONNECTED ? "ok" : "down", ESP.getFreeHeap(), ESP.getFreePsram());
      Serial.printf("last final %s, next %s, opening day %s, err '%s'\n", season.lastFinal.officialDate.c_str(),
        season.next.officialDate.c_str(), season.nextRegular.officialDate.c_str(), netError.c_str());
    } else Serial.println("Unknown. Type help.");
  }
}

// ---------- Phone control page ----------
// http://pnc-scoreboard.local or the address on the screen, from any phone on the same Wi-Fi.
// Everyday controls are open to anyone on the home Wi-Fi. Firmware, the update link, Wi-Fi setup
// and restarts need the PIN (5 wrong tries locks it for 5 minutes).
#include "web_page.h"

WebServer web(80);
bool webUp = false;

int pinWrong = 0; uint32_t pinLockUntil = 0;
uint32_t pendingRestartAt = 0; bool pendingPortal = false;
FwWriter upFw; bool upAuthed = false, upOk = false; String upErr;

const char* modeTag() {
  switch (mode) {
    case M_LIVE: return "Live"; case M_REPLAY: return view.officialDate.length() ? "Replay" : "Demo";
    case M_PREGAME: return "Game day"; case M_FINAL: return "Final"; case M_POSTPONED: return "Today";
    case M_IDLE: return "Next game"; case M_OFFSEASON: return "Off-season";
    default: return netError.length() ? "No data" : "Starting";
  }
}
String scoreLine(GameView& v) { return v.away.abbr + " " + String(v.away.runs) + "  " + v.home.abbr + " " + String(v.home.runs); }
void describe(String& l1, String& l2) {
  switch (mode) {
    case M_LIVE: case M_REPLAY: {
      l1 = scoreLine(view);
      String inn = view.inningState == "Middle" ? "Middle " : view.inningState == "End" ? "End " : view.top ? "Top " : "Bottom ";
      l2 = inn + ordinal(view.inning) + ", " + String(view.outs) + (view.outs == 1 ? " out" : " outs");
      if (mode == M_REPLAY) l2 = (view.officialDate.length() ? "Replaying " + shortDate(view.officialDate) + " \xC2\xB7 " : String("Demo \xC2\xB7 ")) + l2;
      break;
    }
    case M_PREGAME: l1 = view.away.abbr + " @ " + view.home.abbr; l2 = "First pitch " + clockText(view.start); break;
    case M_FINAL: l1 = scoreLine(view); l2 = view.pir().runs > view.opp().runs ? "Pirates win!" : "We'll get 'em next time"; break;
    case M_POSTPONED: l1 = view.away.abbr + " @ " + view.home.abbr; l2 = view.detailed; break;
    case M_IDLE:
      l1 = season.next.valid ? shortDate(season.next.officialDate, true) + (season.next.pirHome() ? " vs " : " at ") + season.next.opp().abbr : String("Not scheduled yet");
      l2 = season.next.valid ? clockText(season.next.start) : String("");
      if (season.lastFinal.valid) l2 += (l2.length() ? " \xC2\xB7 last: " : "Last: ") + resultLine(season.lastFinal);
      break;
    case M_OFFSEASON: {
      if (season.nextRegular.valid) {
        long days = dayNum(season.nextRegular.officialDate) - dayNum(todayStr());
        l1 = days <= 0 ? String("Opening Day!") : String(days) + (days == 1 ? " day to Opening Day" : " days to Opening Day");
        l2 = nextLine(season.nextRegular);
      } else { l1 = "See you in the spring"; l2 = ""; }
      break;
    }
    default: l1 = netError.length() ? "Can't reach MLB" : "Loading the schedule"; l2 = netError; break;
  }
}

void sendText(int code, const String& t) { web.sendHeader("Cache-Control", "no-store"); web.send(code, "text/plain", t); }

void handleStatus() {
  JsonDocument d;
  String l1, l2; describe(l1, l2);
  d["tag"] = modeTag(); d["line1"] = l1; d["line2"] = l2;
  d["live"] = mode == M_LIVE; d["replaying"] = replaying;
  d["lastWin"] = season.lastWin.valid ? resultLine(season.lastWin) : String("");
  d["wifi"] = WiFi.SSID(); d["rssi"] = WiFi.RSSI(); d["dns"] = dnsList(); d["ip"] = WiFi.localIP().toString(); d["host"] = String(HOSTNAME) + ".local";
  d["fw"] = FW_VERSION; d["fwDate"] = FW_DATE; d["trial"] = otaTrial; d["uptime"] = millis() / 1000;
  d["tz"] = tzCode; d["bright"] = brightPct; d["replay"] = replayEveryMin; d["quiet"] = quietText; d["replaypk"] = replayPkSetting;
  time_t now = time(nullptr);
  xSemaphoreTake(lock, portMAX_DELAY);
  d["lastOk"] = S.lastOkAt ? (long)(now - S.lastOkAt) : -1L;
  d["err"] = S.netError;
  d["upd"] = S.updMsg; d["updBusy"] = S.updBusy; d["updPct"] = S.updPct; d["remote"] = S.updRemote;
  d["auto"] = S.autoUpd; d["url"] = S.updBase; d["checked"] = S.lastCheck ? (long)(now - S.lastCheck) : -1L;
  xSemaphoreGive(lock);
  String out; serializeJson(d, out);
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", out);
}

void handleAction() {
  String a = web.arg("do");
  if (a == "replay") {
    if (replaying) { stopReplay(); sendText(200, "Replay stopped"); }
    else if (mode == M_LIVE) sendText(409, "A game is on right now");
    else { requestReplay(); sendText(200, "Replay starting"); }
  }
  else if (a == "stop")      { stopReplay(); sendText(200, "Replay stopped"); }
  else if (a == "fireworks") { startFx(FX_WIN); sendText(200, "Fireworks!"); }
  else if (a == "hr")        { startFx(FX_HR); sendText(200, "Home run!"); }
  else if (a == "slam")      { startFx(FX_SLAM); sendText(200, "Grand slam!"); }
  else if (a == "run")       { startFx(FX_RUN); sendText(200, "Run scores!"); }
  else if (a == "demo")      { std::vector<Step> s; GameView g; builtInDemo(s, g); startReplay(s, g); sendText(200, "Demo starting"); }
  else sendText(400, "Unknown button");
}

void handleSettings() {
  if (web.hasArg("tz")) {
    String t = web.arg("tz"); t.toUpperCase();
    if (t == "ET" || t == "CT" || t == "MT" || t == "AZ" || t == "PT") { tzCode = t; setenv("TZ", posixTz(tzCode), 1); tzset(); }
    else { sendText(400, "Unknown time zone"); return; }
  }
  if (web.hasArg("bright")) { brightPct = constrain(web.arg("bright").toInt(), 5, 100); FastLED.setBrightness(brightPct * 255 / 100); }
  if (web.hasArg("replay")) replayEveryMin = constrain(web.arg("replay").toInt(), 0, 1440);
  if (web.hasArg("quiet")) {
    String q = web.arg("quiet"); q.trim(); int a, b;
    if (q.length() && (sscanf(q.c_str(), "%d-%d", &a, &b) != 2 || a < 0 || a > 23 || b < 0 || b > 23)) { sendText(400, "Night mode hours look wrong"); return; }
    quietText = q;
  }
  if (web.hasArg("replaypk")) replayPkSetting = max(0L, (long)web.arg("replaypk").toInt());
  if (web.arg("save") != "0") saveSettings();
  needRedraw = true;
  sendText(200, "Saved");
}

// PIN check that counts wrong tries. Returns 0 ok, 1 wrong, 2 locked.
int pinCheck(const String& p) {
  if (pinLockUntil && (int32_t)(millis() - pinLockUntil) < 0) return 2;
  pinLockUntil = 0;
  if (p.length() && p == adminPin) { pinWrong = 0; return 0; }
  if (++pinWrong >= 5) { pinWrong = 0; pinLockUntil = millis() + 300000; return 2; }
  return 1;
}
bool requirePin() {
  int r = pinCheck(web.arg("pin"));
  if (r == 0) return true;
  sendText(r == 2 ? 429 : 403, r == 2 ? "Too many wrong tries. Wait 5 minutes" : "Wrong PIN");
  return false;
}

void handleAdmin() {
  if (!requirePin()) return;
  String a = web.arg("do"), v = web.arg("v"); v.trim();
  if (a == "ping") sendText(200, "Unlocked");
  else if (a == "restart" || a == "wifisetup") {
    otaMarkGood();   // reaching this page proves a new version works
    pendingPortal = a == "wifisetup"; pendingRestartAt = millis() + 1500;
    sendText(200, pendingPortal ? "Opening Wi-Fi setup. Join PNC-Scoreboard-Setup" : "Restarting");
  }
  else if (a == "check" || a == "install") {
    xSemaphoreTake(lock, portMAX_DELAY); S.updRequest = a == "check" ? 1 : 2; xSemaphoreGive(lock);
    sendText(200, a == "check" ? "Checking for updates" : "Downloading from the update link");
  }
  else if (a == "auto") {
    bool on = v == "1";
    xSemaphoreTake(lock, portMAX_DELAY); S.autoUpd = on; xSemaphoreGive(lock);
    prefs.begin("pncboard", false); prefs.putBool("autoupd", on); prefs.end();
    sendText(200, on ? "Automatic updates on" : "Automatic updates off");
  }
  else if (a == "url") {
    if (v.length() && !v.startsWith("https://")) { sendText(400, "The link has to start with https://"); return; }
    if (v.length() && !v.endsWith("/")) v += "/";
    xSemaphoreTake(lock, portMAX_DELAY); S.updBase = v; S.updServerOk = false; xSemaphoreGive(lock);
    prefs.begin("pncboard", false); prefs.putString("updurl", v); prefs.end();
    sendText(200, v.length() ? "Update link saved" : "Update link cleared");
  }
  else if (a == "setpin") {
    bool digits = v.length() >= 4 && v.length() <= 8;
    for (char c : v) if (c < '0' || c > '9') digits = false;
    if (!digits) { sendText(400, "Use 4 to 8 digits"); return; }
    adminPin = v; prefs.begin("pncboard", false); prefs.putString("pin", v); prefs.end();
    sendText(200, "PIN changed");
  }
  else sendText(400, "Unknown action");
}

void uploadChunk() {
  HTTPUpload& u = web.upload();
  if (u.status == UPLOAD_FILE_START) {
    upOk = false; upErr = "";
    int r = pinCheck(web.arg("pin"));
    upAuthed = r == 0;
    if (!upAuthed) { upErr = r == 2 ? "Too many wrong tries. Wait 5 minutes" : "Wrong PIN"; return; }
    xSemaphoreTake(lock, portMAX_DELAY);
    bool busy = S.updBusy; if (!busy) { S.updBusy = true; S.updPct = 0; }
    xSemaphoreGive(lock);
    if (busy) { upAuthed = false; upErr = "Another install is running"; return; }
    upFw.reset(0);
    Serial.printf("[ota] receiving %s\n", u.filename.c_str());
    fill_solid(strip, STRIP_N, CRGB::Black); fill_solid(bases, BASE_N, CRGB::Black); FastLED.show();
    drawMessage("Installing an update", "Don't unplug", C_GOLD);
  } else if (!upAuthed) {
    return;
  } else if (u.status == UPLOAD_FILE_WRITE) {
    upFw.write(u.buf, u.currentSize);
  } else if (u.status == UPLOAD_FILE_END) {
    upOk = upFw.end();
    if (!upOk) upErr = upFw.err;
    Serial.printf("[ota] upload %u bytes, %s\n", (unsigned)upFw.got, upOk ? "ok" : upErr.c_str());
  } else if (u.status == UPLOAD_FILE_ABORTED) {
    upFw.fail("Upload stopped partway"); upErr = upFw.err;
  }
}
void uploadDone() {
  if (!upAuthed) { sendText(upErr.startsWith("Too many") ? 429 : 403, upErr.length() ? upErr : "Wrong PIN"); return; }
  if (!upOk) {
    xSemaphoreTake(lock, portMAX_DELAY); S.updBusy = false; xSemaphoreGive(lock);
    needRedraw = true;
    sendText(400, (upErr.length() ? upErr : String("Install failed")) + ". Nothing changed");
    return;
  }
  otaArmTrial(-1);
  xSemaphoreTake(lock, portMAX_DELAY); S.updMsg = "Installed an uploaded file, restarting"; xSemaphoreGive(lock);
  sendText(200, "Installed");
  pendingRestartAt = millis() + 1200;
}

void webStart() {
  web.on("/", HTTP_GET, []() { web.sendHeader("Cache-Control", "no-cache"); web.send_P(200, "text/html", PAGE_HTML); });
  web.on("/icon.svg", HTTP_GET, []() { web.sendHeader("Cache-Control", "max-age=86400"); web.send_P(200, "image/svg+xml", ICON_SVG); });
  web.on("/icon.png", HTTP_GET, []() { web.sendHeader("Cache-Control", "max-age=86400"); web.send_P(200, "image/png", (const char*)ICON_PNG, sizeof(ICON_PNG)); });
  web.on("/api/status", HTTP_GET, handleStatus);
  web.on("/api/action", HTTP_POST, handleAction);
  web.on("/api/settings", HTTP_POST, handleSettings);
  web.on("/api/admin", HTTP_POST, handleAdmin);
  web.on("/update", HTTP_POST, uploadDone, uploadChunk);
  web.onNotFound([]() { web.sendHeader("Location", "/"); web.send(302, "text/plain", ""); });
  web.begin();
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);
  webUp = true;
  Serial.printf("Phone page: http://%s.local or http://%s\n", HOSTNAME, WiFi.localIP().toString().c_str());
}

// Shown for a few seconds after connecting: a QR code that opens the phone page.
void showPhoneScreen(uint32_t ms) {
  String url = "http://" + WiFi.localIP().toString() + "/";
  tft.fillScreen(ILI9341_BLACK);
  tft.fillRect(0, 0, 320, 30, C_GOLD);
  tft.setFont(&FreeSansBold12pt7b); tft.setTextColor(C_BLACK); tft.setCursor(8, 21); tft.print("Phone controls");
  tft.setFont(&FreeSansBold9pt7b); tft.setTextColor(ILI9341_WHITE);
  tft.setCursor(8, 64);  tft.print("Scan with your");
  tft.setCursor(8, 86);  tft.print("phone camera");
  tft.setCursor(8, 108); tft.print("(same Wi-Fi)");
  tft.setFont(nullptr); tft.setTextColor(C_GOLD);
  tft.setCursor(8, 150); tft.print("or open:");
  tft.setTextColor(ILI9341_WHITE);
  tft.setCursor(8, 166); tft.print(url);
  tft.setCursor(8, 182); tft.print(String("http://") + HOSTNAME + ".local");
#if HAVE_QR
  esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
  cfg.display_func = drawQr;
  esp_qrcode_generate(&cfg, url.c_str());
#endif
  uint32_t t0 = millis();
  while (millis() - t0 < ms) { web.handleClient(); delay(5); }
}

// ---------- Main ----------
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== PNC Park scoreboard ===");
  Serial.println(OTA_MARKER);   // keeps the marker in the firmware file (the updater looks for it)
  otaBootCheck();
  pinMode(BOOT_BTN, INPUT_PULLUP);
  bool forcePortal = false;   // Wi-Fi setup again: hold BOOT 3 s while running, or type "setup"

  SPI.begin(TFT_SCK, -1, TFT_MOSI, TFT_CS);
  tft.begin(TFT_SPI_HZ);
  tft.setRotation(ROTATION);
  tft.invertDisplay(INVERT_COLORS);
  canvas = new GFXcanvas16(320, 240);
  if (!canvas->getBuffer()) { delete canvas; canvas = nullptr; Serial.println("No room for the frame buffer, drawing directly"); }

  loadSettings();
  FastLED.addLeds<WS2812B, STRIP_PIN, GRB>(strip, STRIP_N);
  FastLED.addLeds<WS2812B, BASE_PIN, GRB>(bases, BASE_N);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, MAX_MILLIAMPS);
  FastLED.setBrightness(brightPct * 255 / 100);
  FastLED.clear(true);

  drawMessage("Let's Go Bucs!", "Starting up");
  prefs.begin("pncboard", false);
  if (prefs.getBool("portal", false)) { forcePortal = true; prefs.putBool("portal", false); }
  prefs.end();
  connectWifi(forcePortal);
  dnsAddBackups();
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t) { dnsAddBackups(); }, ARDUINO_EVENT_WIFI_STA_GOT_IP);

  drawMessage("Setting the clock...");
  configTzTime(posixTz(tzCode), "pool.ntp.org", "time.google.com");
  uint32_t t0 = millis();
  while (!timeOk() && millis() - t0 < 20000) delay(200);
  applyTestDate();
  if (testDate.length()) Serial.println("TEST DATE in use: " + testDate + " (type 'date off' to clear)");

  lock = xSemaphoreCreateMutex();
  if (otaBootMsg.length()) S.updMsg = otaBootMsg;
  webStart();
  xTaskCreatePinnedToCore(netTask, "net", 16384, nullptr, 1, nullptr, 0);
  showPhoneScreen(9000);   // QR code for the phone page
  bootAt = millis();
  lastReplayEnd = millis() - (uint32_t)max(0, replayEveryMin - 1) * 60000UL;   // first replay about a minute after start
  startFx(FX_HELLO);
  Serial.println("Type 'help' for test commands.");
}

void loop() {
  handleSerial();
  web.handleClient();

  if (pendingRestartAt && (int32_t)(millis() - pendingRestartAt) >= 0) {
    if (pendingPortal) { prefs.begin("pncboard", false); prefs.putBool("portal", true); prefs.end(); drawMessage("Wi-Fi setup", "Restarting into setup...", C_GOLD); }
    else drawMessage("Restarting...");
    delay(300); ESP.restart();
  }

  // a new version is kept once it's on Wi-Fi with this page running for a minute (and, when an
  // update link is set, has reached it)
  if (otaTrial && webUp && WiFi.status() == WL_CONNECTED && millis() - bootAt > 60000) {
    xSemaphoreTake(lock, portMAX_DELAY); bool linkOk = !S.updBase.length() || S.updServerOk; xSemaphoreGive(lock);
    if (linkOk) otaMarkGood();
  }

  // while an update downloads: say so on the screen, LEDs off
  xSemaphoreTake(lock, portMAX_DELAY); bool updBusy = S.updBusy; int updPct = S.updPct; xSemaphoreGive(lock);
  if (updBusy) {
    static uint32_t lastBusyDraw = 0; static int lastPct = -1;
    if (updPct != lastPct || millis() - lastBusyDraw > 3000) {
      lastPct = updPct; lastBusyDraw = millis();
      fill_solid(strip, STRIP_N, CRGB::Black); fill_solid(bases, BASE_N, CRGB::Black); FastLED.show();
      drawMessage("Installing an update", updPct > 0 ? String(updPct) + "%  -  don't unplug" : String("Don't unplug"), C_GOLD);
    }
    delay(20);
    return;
  }
  gameBusy = mode == M_LIVE || replaying || fx != FX_NONE;

  // BOOT button: short press for a replay (press again to stop); hold 3 s for Wi-Fi setup
  static bool lastBtn = true; static uint32_t btnAt = 0, downAt = 0; static bool longDone = false;
  bool btn = digitalRead(BOOT_BTN);
  if (btn != lastBtn && millis() - btnAt > 50) {
    btnAt = millis(); lastBtn = btn;
    if (!btn) { downAt = millis(); longDone = false; }
    else if (!longDone && millis() - downAt < 1500) { if (replaying) stopReplay(); else if (mode != M_LIVE) requestReplay(); }
  }
  if (!btn && !longDone && millis() - downAt > 3000) {
    longDone = true;
    drawMessage("Wi-Fi setup", "Restarting into setup...", C_GOLD);
    prefs.begin("pncboard", false); prefs.putBool("portal", true); prefs.end();
    delay(1500); ESP.restart();
  }

  // pick up news from the network task
  xSemaphoreTake(lock, portMAX_DELAY);
  if (S.version != seenVersion) {
    seenVersion = S.version;
    season = S.season; netError = S.netError;
    chooseMode();
    if (!replaying) needRedraw = true;
  }
  Fx fr = S.fxRequest; S.fxRequest = FX_NONE;
  bool ready = S.replayReady, failed = S.replayFailed;
  std::vector<Step> steps; GameView rg;
  if (ready) { steps.swap(S.steps); rg = S.replayGame; S.replayReady = false; }
  if (failed) S.replayFailed = false;
  xSemaphoreGive(lock);
  if (fr != FX_NONE) startFx(fr);
  if (ready && mode != M_LIVE && !steps.empty()) startReplay(steps, rg);
  if (failed && mode != M_LIVE) { std::vector<Step> s; GameView g; builtInDemo(s, g); startReplay(s, g); }
  if (!replaying && mode == M_REPLAY) { mode = M_BOOT; xSemaphoreTake(lock, portMAX_DELAY); chooseMode(); xSemaphoreGive(lock); needRedraw = true; }

  // automatic replay when nothing is on
  static bool asked = false;
  if (!replaying && (mode == M_IDLE || mode == M_OFFSEASON) && replayEveryMin > 0 && !quietNow()
      && millis() - lastReplayEnd > (uint32_t)replayEveryMin * 60000UL) {
    if (!asked) { requestReplay(); asked = true; }
  } else asked = replaying ? false : asked;
  if (replaying) asked = false;

  tickReplay();
  if (needRedraw || millis() - lastDraw > 20000) redraw();

  static uint32_t lastLed = 0;
  if (millis() - lastLed >= 16) { lastLed = millis(); renderLeds(); }

  if (WiFi.status() != WL_CONNECTED) {
    static uint32_t lastTry = 0;
    if (millis() - lastTry > 15000) { lastTry = millis(); WiFi.reconnect(); }
  }
  delay(2);
}
