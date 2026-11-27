#include <Arduino.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeMonoBold9pt7b.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

#define EPD_CS 10
#define EPD_DC 9
#define EPD_RST 8
#define EPD_BUSY 7
#define EPD_SCK  12
#define EPD_MOSI 11

GxEPD2_BW<GxEPD2_270, GxEPD2_270::HEIGHT>
  display(GxEPD2_270(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));

const int LED_PIN = 48;

const char* WIFI_SSID = "NA";
const char* WIFI_PASS = "NA";
const char* OCEAN_SIDE_URL =
  "https://services.surfline.com/kbyg/spots/forecasts/surf"
  "?spotId=5842041f4e65fad6a7708832&days=2&intervalHours=3";

struct DayForecast {
  int  min = 99;
  int  max = 0;
  bool plus = false;
  char relation[40] = "";
  bool valid = false;
};

DayForecast days[2];   // [0] = today, [1] = tomorrow
uint32_t lastUpdate = 0;
bool haveData = false;

// put function declarations here:
void paperSetup();
void printHello();
void printSmile();
bool connectWiFi();
bool fetchSurf();



void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.printf("Flash %lu MB, PSRAM: %lu bytes\n", ESP.getFlashChipSize()/(1024*1024), ESP.getPsramSize());

  paperSetup();
  printHello();
  bool connected = connectWiFi();
  if (connected){
    rgbLedWrite(LED_PIN, 0, 40, 0);
  }
  else{
    rgbLedWrite(LED_PIN, 40, 0, 0);
  }
  if (connected && fetchSurf()) {
    Serial.printf("%d-%d%s ft, %s\n", days[0].min, days[0].max, days[0].plus ? "+" : "", days[0].relation);  
  } else {
    Serial.println("Fetch failed");
  }
}


void loop() {

}

void paperSetup(){
  SPI.begin(EPD_SCK, -1, EPD_MOSI, EPD_CS);
  display.init(115200, true, 2, false);
  display.setRotation(3);
  display.setFont(&FreeMonoBold9pt7b);
  display.setTextColor(GxEPD_BLACK);
}

void printHello(){
  display.setFullWindow();
  display.firstPage();
  do{
    display.fillScreen(GxEPD_WHITE);
    display.setCursor(10,30);
    display.print("hello world");
    display.drawRect(5,5,254,166, GxEPD_BLACK);
  } while (display.nextPage());

  display.hibernate();
}

bool connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start > 15000) {
      return false;
    }
    delay(250);
  }
  return true;
}

bool fetchSurf() {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.begin(client, OCEAN_SIDE_URL);

  int code = http.GET();
  if (code != 200) {
    Serial.printf("HTTP error %d\n", code);
    http.end();
    return false;
  }
  String body = http.getString();
  http.end();

  // Only keep the fields we use; everything else is thrown away while parsing
  JsonDocument filter;
  filter["data"]["surf"][0]["timestamp"] = true;
  filter["data"]["surf"][0]["utcOffset"] = true;
  filter["data"]["surf"][0]["surf"]["min"] = true;
  filter["data"]["surf"][0]["surf"]["max"] = true;
  filter["data"]["surf"][0]["surf"]["plus"] = true;
  filter["data"]["surf"][0]["surf"]["humanRelation"] = true;

  JsonDocument doc;
  DeserializationError err =
    deserializeJson(doc, body, DeserializationOption::Filter(filter));
  if (err) {
    Serial.printf("JSON error: %s\n", err.c_str());
    return false;
  }

  JsonArray entries = doc["data"]["surf"];
  if (entries.isNull() || entries.size() == 0) return false;

  days[0] = DayForecast();
  days[1] = DayForecast();
  long firstDay = -1;

  for (JsonObject e : entries) {
    long local = e["timestamp"].as<long>() + e["utcOffset"].as<long>() * 3600L;
    long dayNum = local / 86400;              // days since 1970
    int  hour   = (local % 86400) / 3600;     // local hour, 0–23

    if (firstDay < 0) firstDay = dayNum;
    int idx = dayNum - firstDay;              // 0 = today, 1 = tomorrow
    if (idx < 0 || idx > 1) continue;
    if (hour < 6 || hour >= 18) continue;     // daylight only

    DayForecast& d = days[idx];
    int mn = e["surf"]["min"];
    int mx = e["surf"]["max"];

    if (mn < d.min) d.min = mn;
    if (!d.valid || mx > d.max) {             // biggest slot sets the description
      d.max = mx;
      d.plus = e["surf"]["plus"];
      strlcpy(d.relation, e["surf"]["humanRelation"] | "", sizeof(d.relation));
    }
    d.valid = true;
  }
  return days[0].valid || days[1].valid;
}
