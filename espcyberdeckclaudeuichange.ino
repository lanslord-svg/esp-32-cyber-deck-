// =============================================================
//  ESP CyberDeck — Full Firmware  v2.0  (Redesigned UI)
//  Hardware : ESP32-C3 Super Mini V1601
//  Display  : SSD1306 128×64 OLED (I2C)
//  Sensors  : DHT22, DS1307 RTC
//  Buttons  : NEXT (GPIO 4), PREV (GPIO 5), SLEEP (GPIO 6)
//  Battery  : ADC on GPIO 1 via 100kΩ+100kΩ divider
//  Pages    : Clock · Temp/Hum · System · Calendar · Wi-Fi · OTA
// =============================================================

// ── Libraries ────────────────────────────────────────────────
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>
#include <RTClib.h>
#include <WiFi.h>
#include <ArduinoOTA.h>

// ── Wi-Fi credentials ─────────────────────────────────────────
#define WIFI_SSID   "Wokwi-GUEST"
#define WIFI_PASS   ""

// ── OTA hostname ──────────────────────────────────────────────
#define OTA_HOSTNAME  "ESP-CyberDeck"
// #define OTA_PASSWORD "cyberdeck"

// ── Pin definitions ───────────────────────────────────────────
#define PIN_BTN_NEXT    4
#define PIN_BTN_PREV    5
#define PIN_BTN_SLEEP   6
#define PIN_DHT         3
#define PIN_BATT_ADC    1

// ── Display ───────────────────────────────────────────────────
#define SCREEN_WIDTH   128
#define SCREEN_HEIGHT   64
#define OLED_RESET      -1
#define OLED_I2C_ADDR  0x3C

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ── DHT22 ─────────────────────────────────────────────────────
#define DHT_TYPE DHT22
DHT dht(PIN_DHT, DHT_TYPE);

// ── RTC ───────────────────────────────────────────────────────
RTC_DS1307 rtc;

// ── Pages ─────────────────────────────────────────────────────
enum Page {
  PAGE_CLOCK = 0,
  PAGE_TEMP,
  PAGE_SYSTEM,
  PAGE_CALENDAR,
  PAGE_WIFI,
  PAGE_OTA,
  PAGE_COUNT
};
int  currentPage   = PAGE_CLOCK;
bool displayAsleep = false;

// ── Button debounce ───────────────────────────────────────────
#define DEBOUNCE_MS 200
unsigned long lastBtnNext  = 0;
unsigned long lastBtnPrev  = 0;
unsigned long lastBtnSleep = 0;

// ── DHT cache ─────────────────────────────────────────────────
float dhtTemp  = 0.0;
float dhtHumid = 0.0;
unsigned long lastDHTRead = 0;

// ── Battery ───────────────────────────────────────────────────
#define BATT_FULL_V   4.20f
#define BATT_EMPTY_V  3.00f
#define ADC_MAX       4095.0f
#define ADC_VREF      3.1f
#define DIVIDER_RATIO 0.5f

// ── Lookup tables ─────────────────────────────────────────────
const char* dayNames[]   = {"SUN","MON","TUE","WED","THU","FRI","SAT"};
const char* monthNames[] = {"JAN","FEB","MAR","APR","MAY","JUN",
                             "JUL","AUG","SEP","OCT","NOV","DEC"};
const char* dayFull[]    = {"Sunday","Monday","Tuesday","Wednesday",
                             "Thursday","Friday","Saturday"};

// ── Forward declarations ──────────────────────────────────────
void showWelcome();
void drawClock();
void drawTempHum();
void drawSystem();
void drawCalendar();
void drawWiFi();
void drawOTA();
void drawPage(int page);
void drawHeader(const char* title, int pageNum);
void drawPageDots(int current, int total);
float readBattVoltage();
int   battPercent(float v);
float readESPTemp();
bool  isLeapYear(int y);
int   daysInMonth(int m, int y);
int   dayOfWeek(int y, int m, int d);

// =============================================================
//  UI CONSTANTS  (128×64 grid)
//  Header bar  : y=0..13  (14px tall, inverted)
//  Content area: y=15..57 (43px tall)
//  Footer dots : y=59..63 (5px tall)
// =============================================================
#define HDR_H    14    // header height
#define HDR_TY    3    // header text baseline y
#define CONT_Y   16    // content start y
#define FOOT_Y   59    // footer dots y
#define COL1      2    // left column x
#define COL2     66    // right column x (mid)

// =============================================================
//  SETUP
// =============================================================
void setup() {
  Serial.begin(115200);

  pinMode(PIN_BTN_NEXT,  INPUT_PULLUP);
  pinMode(PIN_BTN_PREV,  INPUT_PULLUP);
  pinMode(PIN_BTN_SLEEP, INPUT_PULLUP);

  analogSetAttenuation(ADC_11db);

  Wire.begin();
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR)) {
    Serial.println("SSD1306 fail"); while (true) delay(100);
  }
  display.clearDisplay();
  display.display();

  dht.begin();

  if (!rtc.begin())      Serial.println("DS1307 not found");
  if (!rtc.isrunning())  Serial.println("RTC not running");
  // rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));  // set once then comment

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long wStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wStart < 10000) delay(300);

  ArduinoOTA.setHostname(OTA_HOSTNAME);

  ArduinoOTA.onStart([]() {
    display.clearDisplay();
    display.fillRect(0, 0, 128, 14, SSD1306_WHITE);
    display.setTextColor(SSD1306_BLACK);
    display.setTextSize(1);
    display.setCursor(28, HDR_TY);
    display.print("[ OTA UPDATE ]");
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(30, 28);
    display.print("Receiving...");
    display.display();
  });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    int pct = progress / (total / 100);
    display.clearDisplay();
    display.fillRect(0, 0, 128, 14, SSD1306_WHITE);
    display.setTextColor(SSD1306_BLACK);
    display.setTextSize(1);
    display.setCursor(28, HDR_TY);
    display.print("[ OTA UPDATE ]");
    display.setTextColor(SSD1306_WHITE);
    // outer bar
    display.drawRect(4, 22, 120, 10, SSD1306_WHITE);
    // filled progress
    display.fillRect(5, 23, (118 * pct) / 100, 8, SSD1306_WHITE);
    // percent text
    char buf[6]; snprintf(buf, sizeof(buf), "%d%%", pct);
    display.setCursor(54, 36);
    display.print(buf);
    // corner brackets for style
    display.drawFastHLine(0,  20,  8, SSD1306_WHITE);
    display.drawFastHLine(120,20,  8, SSD1306_WHITE);
    display.drawFastVLine(0,  20,  4, SSD1306_WHITE);
    display.drawFastVLine(127,20,  4, SSD1306_WHITE);
    display.display();
  });

  ArduinoOTA.onEnd([]() {
    display.clearDisplay();
    display.fillRect(0, 0, 128, 14, SSD1306_WHITE);
    display.setTextColor(SSD1306_BLACK);
    display.setTextSize(1);
    display.setCursor(28, HDR_TY);
    display.print("[ OTA UPDATE ]");
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(22, 28);
    display.print("DONE! Rebooting..");
    display.display();
    delay(1000);
  });

  ArduinoOTA.onError([](ota_error_t err) {
    display.clearDisplay();
    display.fillRect(0, 0, 128, 14, SSD1306_WHITE);
    display.setTextColor(SSD1306_BLACK);
    display.setTextSize(1);
    display.setCursor(34, HDR_TY);
    display.print("OTA ERROR");
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(10, 28);
    display.print("Code: ");
    display.print(err);
    display.display();
    delay(2000);
  });

  ArduinoOTA.begin();

  dhtTemp  = dht.readTemperature();
  dhtHumid = dht.readHumidity();
  lastDHTRead = millis();

  showWelcome();
}

// =============================================================
//  LOOP
// =============================================================
void loop() {
  ArduinoOTA.handle();

  if (digitalRead(PIN_BTN_NEXT) == LOW && millis() - lastBtnNext > DEBOUNCE_MS) {
    lastBtnNext = millis();
    if (displayAsleep) { displayAsleep = false; display.ssd1306_command(SSD1306_DISPLAYON); }
    else currentPage = (currentPage + 1) % PAGE_COUNT;
  }

  if (digitalRead(PIN_BTN_PREV) == LOW && millis() - lastBtnPrev > DEBOUNCE_MS) {
    lastBtnPrev = millis();
    if (displayAsleep) { displayAsleep = false; display.ssd1306_command(SSD1306_DISPLAYON); }
    else currentPage = (currentPage - 1 + PAGE_COUNT) % PAGE_COUNT;
  }

  if (digitalRead(PIN_BTN_SLEEP) == LOW && millis() - lastBtnSleep > DEBOUNCE_MS) {
    lastBtnSleep = millis();
    displayAsleep = !displayAsleep;
    display.ssd1306_command(displayAsleep ? SSD1306_DISPLAYOFF : SSD1306_DISPLAYON);
  }

  if (millis() - lastDHTRead >= 2000) {
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    if (!isnan(t)) dhtTemp  = t;
    if (!isnan(h)) dhtHumid = h;
    lastDHTRead = millis();
  }

  if (!displayAsleep) drawPage(currentPage);
  delay(100);
}

// =============================================================
//  SHARED UI PRIMITIVES
// =============================================================

// Inverted header bar with centred title
void drawHeader(const char* title, int pageNum) {
  display.fillRect(0, 0, SCREEN_WIDTH, HDR_H, SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK);
  display.setTextSize(1);
  int tw = strlen(title) * 6;
  display.setCursor((SCREEN_WIDTH - tw) / 2, HDR_TY);
  display.print(title);
  display.setTextColor(SSD1306_WHITE);
}

// Page indicator dots at bottom
void drawPageDots(int current, int total) {
  int dotW   = 5;                          // dot size
  int gap    = 3;                          // gap between dots
  int totalW = total * dotW + (total-1) * gap;
  int startX = (SCREEN_WIDTH - totalW) / 2;
  for (int i = 0; i < total; i++) {
    int x = startX + i * (dotW + gap);
    if (i == current)
      display.fillRect(x, FOOT_Y, dotW, 4, SSD1306_WHITE);   // filled = current
    else
      display.drawRect(x, FOOT_Y, dotW, 4, SSD1306_WHITE);   // outline = others
  }
}

// Thin outer border frame (decorative)
void drawFrame() {
  display.drawRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, SSD1306_WHITE);
}

// Corner bracket decoration
void drawCorners() {
  // top-left
  display.drawFastHLine(1, 1, 5, SSD1306_WHITE);
  display.drawFastVLine(1, 1, 4, SSD1306_WHITE);
  // top-right
  display.drawFastHLine(122, 1, 5, SSD1306_WHITE);
  display.drawFastVLine(126, 1, 4, SSD1306_WHITE);
  // bottom-left
  display.drawFastHLine(1, 62, 5, SSD1306_WHITE);
  display.drawFastVLine(1, 59, 4, SSD1306_WHITE);
  // bottom-right
  display.drawFastHLine(122, 62, 5, SSD1306_WHITE);
  display.drawFastVLine(126, 59, 4, SSD1306_WHITE);
}

// =============================================================
//  WELCOME SCREENS
// =============================================================
void showWelcome() {
  // ── Screen 1 ──────────────────────────────────────────────
  display.clearDisplay();
  // Outer border
  display.drawRect(0, 0, 128, 64, SSD1306_WHITE);
  display.drawRect(2, 2, 124, 60, SSD1306_WHITE);
  // Big title
  display.setTextSize(2);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(8, 15);
  display.print("ESP");
  // Subtitle
  display.setTextSize(2);
  display.setCursor(8, 37);
  display.print("CyberDeck");
  // Corner ticks
  drawCorners();
  display.display();
  delay(2200);

  // ── Screen 2 ──────────────────────────────────────────────
  display.clearDisplay();
  display.drawRect(0, 0, 128, 64, SSD1306_WHITE);
  // Inverted welcome bar
  display.fillRect(0, 0, 128, 14, SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK);
  display.setTextSize(1);
  display.setCursor(34, HDR_TY);
  display.print("WELCOME");
  // Name
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(12, 24);
  display.print("Mr. Subhranil");
  // Small tagline
  display.setCursor(10, 42);
  display.print("Portable Monitor");
  // Dots animation strip
  display.drawFastHLine(10, 55, 108, SSD1306_WHITE);
  display.display();
  delay(2200);
}

// =============================================================
//  PAGE DISPATCHER
// =============================================================
void drawPage(int page) {
  switch (page) {
    case PAGE_CLOCK:    drawClock();    break;
    case PAGE_TEMP:     drawTempHum();  break;
    case PAGE_SYSTEM:   drawSystem();   break;
    case PAGE_CALENDAR: drawCalendar(); break;
    case PAGE_WIFI:     drawWiFi();     break;
    case PAGE_OTA:      drawOTA();      break;
  }
}

// =============================================================
//  PAGE 1 — CLOCK
//  Layout (128×64):
//  [===== CLOCK  1/6 =====]   ← inverted header 0..13
//  HH:MM                       ← large time  y=17
//  :SS  AM/PM                  ← seconds + meridiem y=17
//  ─────────────────────────   ← divider y=35
//  DAY NAME          DATE      ← y=39
//  ● ● ● ● ● ● ●              ← page dots y=59
// =============================================================
void drawClock() {
  DateTime now = rtc.now();

  int  h12  = now.hour() % 12; if (h12 == 0) h12 = 12;
  bool isPM = now.hour() >= 12;

  display.clearDisplay();

  // Header
  drawHeader(" CLOCK ", 0);

  // Hours + Minutes — size 2 (12px wide, 16px tall)
  char hmBuf[6];
  snprintf(hmBuf, sizeof(hmBuf), "%02d:%02d", h12, now.minute());
  display.setTextSize(2);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(COL1, 17);
  display.print(hmBuf);

  // Seconds — size 1 right after
  char secBuf[4];
  snprintf(secBuf, sizeof(secBuf), ":%02d", now.second());
  display.setTextSize(1);
  display.setCursor(COL1 + 60, 23);
  display.print(secBuf);

  // AM/PM box (inverted small box)
  display.fillRect(100, 17, 26, 11, SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK);
  display.setCursor(103, 19);
  display.print(isPM ? " PM" : " AM");
  display.setTextColor(SSD1306_WHITE);

  // Divider
  display.drawFastHLine(COL1, 35, 124, SSD1306_WHITE);

  // Day name
  display.setTextSize(1);
  display.setCursor(COL1, 39);
  display.print(dayFull[now.dayOfTheWeek()]);

  // Date right-aligned: 2 FEB 2026
  char dateBuf[14];
  snprintf(dateBuf, sizeof(dateBuf), "%d %s %d",
           now.day(), monthNames[now.month()-1], now.year());
  int dw = strlen(dateBuf) * 6;
  display.setCursor(SCREEN_WIDTH - dw - 2, 39);
  display.print(dateBuf);

  // Thin separator before footer
  display.drawFastHLine(COL1, 56, 124, SSD1306_WHITE);

  drawPageDots(PAGE_CLOCK, PAGE_COUNT);
  display.display();
}

// =============================================================
//  PAGE 2 — TEMP & HUMIDITY
//  [=== ENVIRONMENT 2/6 ==]
//  TEMP        HUMIDITY
//  29.5°C      72%
//  85.1°F      RH
//  ─────────────────────
//  ● ○ ○ ○ ○ ○
// =============================================================
void drawTempHum() {
  float tempF = dhtTemp * 9.0f / 5.0f + 32.0f;

  display.clearDisplay();
  drawHeader("WEATHER", 1);

  // Column labels
 // display.setTextSize(1);
 // display.setTextColor(SSD1306_WHITE);
  //display.setCursor(COL1, CONT_Y);
 // display.print("TEMPERATURE");
  //display.setCursor(COL2 + 4, CONT_Y);
  //display.print("HUMIDITY");

  // Thin column divider
  display.drawFastVLine(63, CONT_Y, 38, SSD1306_WHITE);

  // Celsius — large
  display.setTextSize(2);
  char cBuf[7];
  snprintf(cBuf, sizeof(cBuf), "%.1f", dhtTemp);
  display.setCursor(COL1, 20);
  display.print(cBuf);
  display.setTextSize(1);
  display.setCursor(COL1, 22);
  // degree symbol workaround — draw a small circle
  int cx = COL1 + strlen(cBuf) * 12;
  display.drawCircle(cx + 2, 27, 2, SSD1306_WHITE);
  display.setCursor(cx + 6, 30);
  display.print("C");

  // Fahrenheit small
  display.setTextSize(1);
  char fBuf[9];
  snprintf(fBuf, sizeof(fBuf), "%.1f F", tempF);
  display.setCursor(COL1, 44);
  display.print(fBuf);

  // Humidity — large
  display.setTextSize(2);
  char hBuf[5];
  snprintf(hBuf, sizeof(hBuf), "%.0f", dhtHumid);
  display.setCursor(COL2 + 3, 23);
  display.print(hBuf);
  display.setTextSize(1);
  display.setCursor(COL2 + 2 + strlen(hBuf) * 12, 26);
  display.print("%");

  // RH label
  display.setTextSize(1);
  display.setCursor(COL2 + 2, 44);
  display.print("RH");

  // Footer
  display.drawFastHLine(COL1, 56, 124, SSD1306_WHITE);
  drawPageDots(PAGE_TEMP, PAGE_COUNT);
  display.display();
}

// =============================================================
//  PAGE 3 — SYSTEM
//  [====== SYSTEM 3/6 ====]
//  BAT [==========] 85%
//  VOLT: 4.05V   CHIP: 41C
//  ─────────────────────
//  ○ ● ○ ○ ○ ○
// =============================================================
void drawSystem() {
  float voltage = readBattVoltage();
  int   pct     = battPercent(voltage);
  float espTemp = readESPTemp();

  display.clearDisplay();
  drawHeader("SYSTEM", 2);

  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  // ── Battery label + percent ───────────────────────────────
  display.setCursor(COL1, CONT_Y);
  display.print("BAT");

  char pBuf[6]; snprintf(pBuf, sizeof(pBuf), "%3d%%", pct);
  display.setCursor(102, CONT_Y);
  display.print(pBuf);

  // ── Battery bar ───────────────────────────────────────────
  // outline
  display.drawRect(COL1, 26, 94, 10, SSD1306_WHITE);
  // nub
  display.drawRect(COL1 + 94, 28, 4, 6, SSD1306_WHITE);
  // fill
  int fillW = (92 * pct) / 100;
  display.fillRect(COL1 + 1, 27, fillW, 8, SSD1306_WHITE);

  // Low battery warning — invert bar area when <= 20%
  if (pct <= 20) {
    // blink effect: show warning text inside bar
    display.setTextColor(SSD1306_BLACK);
    display.setCursor(28, 28);
    display.print("LOW BATTERY");
    display.setTextColor(SSD1306_WHITE);
  }

  // ── Divider ───────────────────────────────────────────────
  display.drawFastHLine(COL1, 39, 124, SSD1306_WHITE);

  // ── Voltage (left) ───────────────────────────────────────
  display.setCursor(COL1, 42);
  display.print("VOLT:");
  char vBuf[7]; snprintf(vBuf, sizeof(vBuf), "%.2fV", voltage);
  display.setCursor(COL1, 52);
  display.print(vBuf);

  // ── ESP chip temp (right) ─────────────────────────────────
  display.setCursor(COL2 + 4, 42);
  display.print("CHIP TEMP:");
  display.setCursor(COL2 + 4, 52);
  if (espTemp < 0) {
    display.print("N/A");
  } else {
    char tBuf[7]; snprintf(tBuf, sizeof(tBuf), "%.0f C", espTemp);
    display.print(tBuf);
  }

  // Vertical divider between volt / chip temp
  display.drawFastVLine(63, 39, 18, SSD1306_WHITE);

 // drawPageDots(PAGE_SYSTEM, PAGE_COUNT);
  display.display();
}

// =============================================================
//  PAGE 4 — CALENDAR
//  [===== CALENDAR 4/6 ===]
//  FEB 2026
//  Su Mo Tu We Th Fr Sa
//  ─────────────────────
//   1  2 [3]  4  5  6  7
//   ...
// =============================================================
void drawCalendar() {
  DateTime now     = rtc.now();
  int year         = now.year();
  int month        = now.month();
  int today        = now.day();
  int dim          = daysInMonth(month, year);
  int startDow     = dayOfWeek(year, month, 1);

  display.clearDisplay();
  display.setTextSize(1);

  // Month/Year — full-width inverted bar
  display.fillRect(0, 0, SCREEN_WIDTH, 10, SSD1306_WHITE);
  char mhdr[12];
  snprintf(mhdr, sizeof(mhdr), "%s %d", monthNames[month - 1], year);
  for (char* p = mhdr; *p; ++p) *p = toupper(*p);
  int mw = strlen(mhdr) * 6;
  display.setTextColor(SSD1306_BLACK);
  display.setCursor((SCREEN_WIDTH - mw) / 2, 2);
  display.print(mhdr);
  display.setTextColor(SSD1306_WHITE);

  // Day-of-week labels
  const char* dols[] = {"Su","Mo","Tu","We","Th","Fr","Sa"};
  for (int i = 0; i < 7; i++) {
    display.setCursor(1 + i * 18, 12);
    display.print(dols[i]);
  }

  // Divider
  display.drawFastHLine(0, 21, SCREEN_WIDTH, SSD1306_WHITE);

  // Date grid — 6 rows x 7px, 7 cols x 18px
  int col = startDow;
  int row = 0;
  for (int d = 1; d <= dim; d++) {
    int x = 1 + col * 18;
    int y = 23 + row * 7;

    if (y > 62) break;

    if (d == today) {
      display.fillRect(x - 1, y - 1, 15, 8, SSD1306_WHITE);
      display.setTextColor(SSD1306_BLACK);
    } else {
      display.setTextColor(SSD1306_WHITE);
    }

    display.setCursor((d < 10) ? x + 4 : x, y);
    display.print(d);
    display.setTextColor(SSD1306_WHITE);

    col++;
    if (col == 7) { col = 0; row++; }
  }

  display.display();
}
// =============================================================
//  PAGE 5 — WI-FI
//  [===== WIFI  5/6 ======]
//  SSID: HomeWiFi
//  RSSI: -58dBm  [||||]
//  IP: 192.168.1.102
//  ● ● ● ● ○ ○
// =============================================================
void drawWiFi() {
  display.clearDisplay();
  drawHeader(" WI-FI ", 4);

  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  if (WiFi.status() == WL_CONNECTED) {
    // SSID
    display.setCursor(COL1, CONT_Y);
    display.print("SSID:");
    String ssid = WiFi.SSID();
    if (ssid.length() > 14) ssid = ssid.substring(0, 13) + "~";
    display.setCursor(38, CONT_Y);
    display.print(ssid);

    // Divider
    display.drawFastHLine(COL1, 26, 124, SSD1306_WHITE);

    // RSSI value
    int rssi = WiFi.RSSI();
    display.setCursor(COL1, 29);
    display.print("SIG:");
    char rBuf[10]; snprintf(rBuf, sizeof(rBuf), "%ddBm", rssi);
    display.setCursor(COL1, 39);
    display.print(rBuf);

    // Signal bars (4 bars) on the right
    int bars = (rssi >= -55) ? 4 : (rssi >= -65) ? 3 : (rssi >= -75) ? 2 : 1;
    for (int i = 0; i < 4; i++) {
      int bh = 4 + i * 3;
      int bx = 88 + i * 8;
      int by = 44 - bh;
      if (i < bars) display.fillRect(bx, by, 6, bh, SSD1306_WHITE);
      else          display.drawRect(bx, by, 6, bh, SSD1306_WHITE);
    }

    // Divider
    display.drawFastHLine(COL1, 50, 124, SSD1306_WHITE);

    // IP
    display.setCursor(COL1, 52);
    display.print(WiFi.localIP().toString());

  } else {
    // Not connected state
    display.setCursor(COL1, CONT_Y + 4);
    display.print("[ NOT CONNECTED ]");
    display.setCursor(COL1, CONT_Y + 18);
    display.print("Check SSID/Password");
    display.setCursor(COL1, CONT_Y + 30);
    display.print("and reboot device.");
  }

  //drawPageDots(PAGE_WIFI, PAGE_COUNT);
  display.display();
}

// =============================================================
//  PAGE 6 — OTA
//  [====== OTA  6/6 ======]
//  HOST: ESP-CyberDeck
//  IP  : 192.168.1.102
//  ─────────────────────
//  STATUS: READY
//  ○ ○ ○ ○ ○ ●
// =============================================================
void drawOTA() {
  display.clearDisplay();
  drawHeader("OTA UPDATE ", 5);

  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  display.setCursor(COL1, CONT_Y);
  display.print("HOST:");
  display.setCursor(COL1, CONT_Y + 10);
  display.print(OTA_HOSTNAME);

  display.drawFastHLine(COL1, CONT_Y + 21, 124, SSD1306_WHITE);

  if (WiFi.status() == WL_CONNECTED) {
    display.setCursor(COL1, CONT_Y + 24);
    display.print("IP : " + WiFi.localIP().toString());
    //display.setCursor(COL1, CONT_Y + 34);
    //display.print(WiFi.localIP().toString());

   // display.drawFastHLine(COL1, 54, 124, SSD1306_WHITE);

    // Status badge — inverted
    //display.fillRect(COL1, 56, 70, 7, SSD1306_WHITE);
   // display.setTextColor(SSD1306_BLACK);
    display.setCursor(COL1 + 2, 52);
    display.print("> READY FOR OTA");
    display.setTextColor(SSD1306_WHITE);
  } else {
    display.setCursor(COL1, CONT_Y + 24);
    display.print("WiFi not connected.");
    display.setCursor(COL1, CONT_Y + 36);
    display.print("OTA unavailable.");
  }

  //drawPageDots(PAGE_OTA, PAGE_COUNT);
  display.display();
}

// =============================================================
//  HELPERS
// =============================================================
float readBattVoltage() {
  long sum = 0;
  for (int i = 0; i < 16; i++) { sum += analogRead(PIN_BATT_ADC); delayMicroseconds(100); }
  float adcV = (sum / 16.0f / ADC_MAX) * ADC_VREF;
  return adcV / DIVIDER_RATIO;
}

int battPercent(float v) {
  if (v >= BATT_FULL_V)  return 100;
  if (v <= BATT_EMPTY_V) return 0;
  return (int)(((v - BATT_EMPTY_V) / (BATT_FULL_V - BATT_EMPTY_V)) * 100.0f);
}

float readESPTemp() {
  float t = temperatureRead();
  if (t < 0) return 42.0f;   // Wokwi placeholder
  return t;
}

bool isLeapYear(int y) {
  return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

int daysInMonth(int m, int y) {
  const int days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  if (m == 2 && isLeapYear(y)) return 29;
  return days[m - 1];
}

int dayOfWeek(int y, int m, int d) {
  static const int t[] = {0,3,2,5,0,3,5,1,4,6,2,4};
  if (m < 3) y--;
  return (y + y/4 - y/100 + y/400 + t[m-1] + d) % 7;
}

