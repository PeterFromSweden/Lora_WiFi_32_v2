#include "esp_sleep.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Wire.h>
#include "ExtendedDisplay.h"
#include <vector>

#include "Credentials.h"
// Credentials.h should contain the following:
//const char* ssid = "SSID";
//const char* password = "password";
//const String serverUrl = "http://server/site-check/";

ExtendedDisplay display(ArialMT_Plain_16, 16);
bool ledBlink = false;

const int FETCH_INTERVAL_MS = 10 * 60 * 1000; // 10 minutes
const int ALTERNATE_MS = 10 * 1000;           // weather <-> sopor every 10 s

// Screens from the last good fetch (used only when there is no warning)
std::vector<String> weatherLines;
std::vector<String> soporLines;

std::vector<String> toLines(JsonArray arr);
void showLines(const std::vector<String> &lines);

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("---------------");
  pinMode(LED, OUTPUT);
  //pinMode(Vext, OUTPUT);
  //VextOutput(true);
  // Initialize OLED display
  display.init();
  display.println("FW 1.1.0");
  delay(1000);
}

void loop() {
  fetchAndDisplay();
  int timeToGo = FETCH_INTERVAL_MS;
  bool showingSopor = false;
  while(timeToGo > 0) {
    if( ledBlink ) {
      digitalWrite(LED, 1); // 1 = ON, 0 = OFF
      sleepDelay(20);
      digitalWrite(LED, 0); // 1 = ON, 0 = OFF
      sleepDelay(1000 - 20);
      timeToGo -= 1000;
    }
    else if( !soporLines.empty() )
    {
      // No warning: alternate weather and next waste collection
      int step = min(ALTERNATE_MS, timeToGo);
      sleepDelay(step);
      timeToGo -= step;
      if( timeToGo > 0 ) {
        showingSopor = !showingSopor;
        showLines(showingSopor ? soporLines : weatherLines);
      }
    }
    else
    {
      sleepDelay(timeToGo);
      timeToGo = 0;
    }
  }
}

void sleepDelay(int millisec)
{
  esp_sleep_enable_timer_wakeup(millisec * 1000);
  esp_light_sleep_start();
}

bool waitForWifi(int timeoutMs = 8000) {
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start > timeoutMs) return false;
    delay(200);
  }
  return true;
}

void connectToWifi() {
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.mode(WIFI_OFF);
    delay(50);
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);
    if (!waitForWifi()) {
      displayError("WiFi Timeout");
    }
    delay(300); // allow DHCP + DNS settle
  }
}

void disconnectWifi()
{
  if (WiFi.status() == WL_CONNECTED) {
    WiFi.disconnect(true);
  }
  
  WiFi.mode(WIFI_OFF);
}

int httpGetWithRetry(HTTPClient &http, int retries = 3) {
  int code;
  for (int i = 0; i < retries; i++) {
    code = http.GET();
    if (code > 0) return code;
    Serial.printf("HTTP GET failed (%d), retry %d\n", code, i+1);
    delay(300);
  }
  return code;
}

void fetchAndDisplay() {
  // Etablish WiFi
  connectToWifi();
  if (WiFi.status() != WL_CONNECTED) {
    displayError("WiFi Disconnected");
    return;
  }

  // Get HTTP response
  HTTPClient http;
  http.setTimeout(6000);       // default is too low
  http.setReuse(false);        // prevents stale sockets
  http.begin(serverUrl);
  
  int httpResponseCode = httpGetWithRetry(http);
  if (httpResponseCode <= 0) {
    displayError("HTTP Fail " + String(httpResponseCode));
    return;
  }

  // Deserialize
  display.clearScreen();
  String payload = http.getString();
  
  http.end();
  disconnectWifi();

  // Room for site-check list + weather + sopor (200 was too small)
  StaticJsonDocument<2048> doc;
  DeserializationError error = deserializeJson(doc, payload);
  
  if (error) {
    displayError("JSON parse error");
    return;
  }
  
  weatherLines = toLines(doc["weather"]);
  soporLines = toLines(doc["sopor"]);   // empty with older router scripts

  // Warning or not?
  int warning = doc["warning"];
  if( warning )
  {
    ledBlink = true;
    showLines(toLines(doc["site-check"]));
  }
  else
  {
    ledBlink = false;
    showLines(weatherLines);
  }
}

std::vector<String> toLines(JsonArray arr) {
  std::vector<String> lines;
  for (JsonVariant v : arr) {
    lines.push_back(v.as<String>());
  }
  return lines;
}

void showLines(const std::vector<String> &lines) {
  if(lines.size() < 4)
  {
    display.setFont(ArialMT_Plain_24, 21);
  }
  else if(lines.size() < 5)
  {
    display.setFont(ArialMT_Plain_16, 16);
  }
  else
  {
    display.setFont(ArialMT_Plain_10, 9);
  }
  display.clearScreen();
  for(const String &line : lines)
  {
    display.println(line);
  }
  display.display();
}

void displayError(String message) {
  display.clearScreen();
  display.println("Error:");
  display.println(message);
  display.display();
  ledBlink = true;
}

void VextOutput(bool newState)
{
  digitalWrite(Vext, !newState); // Active low
}
