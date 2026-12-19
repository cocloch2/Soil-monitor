#include <Arduino.h>
#include <WiFi.h>
#include "net.h"

char ssid[] = SSID;
char pass[] = PASSWORD;

// Server settings
const char server[] = IP;
const int  port     = PORT;
const char path[]   = "/api/moisture";

const int soilPin        = 0;  // GPIO0 on the XIAO ESP32-C6
const int sensorPowerPin = 1;  // powers the sensor so it's off during sleep

const uint64_t SLEEP_US = 15ULL * 60ULL * 1000000ULL;  // 15 minutes in microseconds

// Function declarations
int  getSoilMoisture();
bool connectWiFi();
bool sendReading(int value);
void goToSleep();

RTC_DATA_ATTR bool    wifiCached = false;
RTC_DATA_ATTR uint8_t cachedBssid[6];
RTC_DATA_ATTR int32_t cachedChannel = 0;

void setup() {
  Serial.begin(115200);
  unsigned long t = millis();

  analogReadResolution(10);                    // 0-1023, matches your old range
  analogSetPinAttenuation(soilPin, ADC_11db);  // full 0-3.3 V input range

  pinMode(sensorPowerPin, OUTPUT);
  digitalWrite(sensorPowerPin, LOW);

  // Read the sensor before turning Wi-Fi on (radio noise affects the ADC)
  int value = getSoilMoisture();
  Serial.print("Soil Moisture Value: ");
  Serial.println(value);

  if (connectWiFi()) {
    sendReading(value);
  } else {
    Serial.println("Wi-Fi failed, skipping this reading");
  }

  goToSleep();
}

void loop() {
  // Never reached: the board reboots after each deep sleep
}

int getSoilMoisture() {
  digitalWrite(sensorPowerPin, HIGH);
  delay(300);                          // let the sensor settle
  long sum = 0;
  const int samples = 8;
  for (int i = 0; i < samples; i++) {
    sum += analogRead(soilPin);
    delay(5);
  }
  digitalWrite(sensorPowerPin, LOW);
  return sum / samples;
}

bool connectWiFi() {
  WiFi.persistent(false);   // don't write Wi-Fi settings to flash on every wake
  WiFi.mode(WIFI_STA);

  // skip the channel scan using cached info
  if (wifiCached) {
    WiFi.begin(ssid, pass, cachedChannel, cachedBssid, true);

    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 5000) {
      delay(50);
    }

    if (WiFi.status() != WL_CONNECTED) {
      // Router changed channel or was replaced: forget the cache and do a full scan
      Serial.println("Cached connect failed, doing full scan");
      wifiCached = false;
      WiFi.disconnect(true);
      delay(100);
      WiFi.mode(WIFI_STA);
    }
  }

  // normal connect (first boot, or the fast path failed)
  if (!wifiCached) {
    WiFi.begin(ssid, pass);

    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
      delay(100);
    }
  }

  if (WiFi.status() != WL_CONNECTED) return false;

  memcpy(cachedBssid, WiFi.BSSID(), 6);
  cachedChannel = WiFi.channel();
  wifiCached = true;

  Serial.print("Connected. IP: ");
  Serial.println(WiFi.localIP());
  return true;
}

bool sendReading(int value) {
  WiFiClient client;

  if (!client.connect(server, port)) {
    Serial.println("Connection to server failed");
    return false;
  }

  String body = "{\"moisture\":" + String(value) + "}";

  client.print("POST ");
  client.print(path);
  client.println(" HTTP/1.1");
  client.print("Host: ");
  client.println(server);
  client.println("Content-Type: application/json");
  client.print("Content-Length: ");
  client.println(body.length());
  client.println("Connection: close");
  client.println();
  client.print(body);

  // Print the server's response (5 s timeout)
  unsigned long timeout = millis();
  while (client.connected() && millis() - timeout < 5000) {
    while (client.available()) {
      Serial.write(client.read());
      timeout = millis();
    }
  }
  client.stop();
  return true;
}

void goToSleep() {
  Serial.println("Going to sleep for 15 minutes...");
  Serial.flush();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  esp_sleep_enable_timer_wakeup(SLEEP_US);
  esp_deep_sleep_start();
}