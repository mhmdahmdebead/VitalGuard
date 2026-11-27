// ===== VitalGuard - Nurse Station (FINAL) =====
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <MQTT.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---- Network + login: kept in secrets.h (NOT on GitHub) ----
#include "secrets.h"
#include "ca_cert.h"
const int PORT = 8883;                        // MQTT over TLS

// ---- Pins ----
#define PIN_SDA      6
#define PIN_SCL      7
#define PIN_GREEN    3
#define PIN_RED      1     // <- the pin your red LED wire is on
#define PIN_BUZZ     10
#define PIN_SILENCE  9     // BOOT button

WiFiClientSecure net;
MQTTClient mqtt(256);
Adafruit_SSD1306 display(128, 64, &Wire, -1);

int    hr = 0, spo2 = 0;
float  temp = 0;
String sensor = "OFF";
String alarmReason = "NORMAL";
bool   patientOnline = true;
bool   silenced = false;
unsigned long lastDraw = 0;

// Runs every time a message arrives
void onMessage(String &topic, String &payload) {
  Serial.println(topic + " : " + payload);
  JsonDocument doc;

  if (topic == "vitalguard/patient1/vitals" && !deserializeJson(doc, payload)) {
    hr     = doc["hr"];
    spo2   = doc["spo2"];
    temp   = doc["temp"];
    sensor = doc["sig"] | "OK";
  }
  if (topic == "vitalguard/patient1/alarm" && !deserializeJson(doc, payload)) {
    String newReason = doc["reason"].as<String>();
    if (newReason != alarmReason) silenced = false;   // new alarm -> sound again
    alarmReason = newReason;
  }
  if (topic == "vitalguard/patient1/status") {
    patientOnline = (payload == "online");
    if (!patientOnline) silenced = false;
  }
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_NAME, WIFI_PASS);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);         // C3 SuperMini antenna fix
  Serial.print("Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println(" OK");
}

void connectMQTT() {
  Serial.print("MQTT (TLS)");
  while (!mqtt.connect("vg-nurse1", USER, PASS)) {
    Serial.print(" refused, code ");
    Serial.println(mqtt.returnCode());
    delay(2000);
  }
  Serial.println(" OK");
  mqtt.subscribe("vitalguard/patient1/vitals");
  mqtt.subscribe("vitalguard/patient1/alarm");
  mqtt.subscribe("vitalguard/patient1/status");
  mqtt.publish("vitalguard/nurse/status", "online", true, 1);
}

void drawScreen(bool danger, String shown) {
  bool ok = (sensor == "OK" || sensor == "DEMO");
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("VitalGuard - Nurse");
  display.println("---------------------");
  display.println(ok ? "HR  : " + String(hr) + " bpm" : "HR  : --");
  display.println(ok ? "SpO2: " + String(spo2) + " %"  : "SpO2: --");
  display.println("Temp: " + String(temp, 1) + " C");
  if      (sensor == "OK")   display.println("Sensor: OK");
  else if (sensor == "DEMO") display.println("Sensor: DEMO MODE");
  else if (sensor == "WAIT") display.println("Sensor: MEASURING...");
  else                       display.println("Sensor: NO FINGER");
  if (danger) {
    display.println("ALARM: " + shown);
    if (silenced) display.println("(silenced)");
  } else {
    display.println("Status: NORMAL");
  }
  display.display();
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  pinMode(PIN_GREEN, OUTPUT);
  pinMode(PIN_RED, OUTPUT);
  pinMode(PIN_BUZZ, OUTPUT);
  pinMode(PIN_SILENCE, INPUT_PULLUP);

  Wire.begin(PIN_SDA, PIN_SCL);
  display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  connectWiFi();
  net.setCACert(CA_CERT);                     // trust only OUR CA
  mqtt.begin(BROKER, PORT, net);
  mqtt.setKeepAlive(5);
  mqtt.setWill("vitalguard/nurse/status", "offline", true, 1);
  mqtt.onMessage(onMessage);
  connectMQTT();
}

void loop() {
  mqtt.loop();
  if (WiFi.status() != WL_CONNECTED) connectWiFi();
  if (!mqtt.connected()) connectMQTT();

  if (digitalRead(PIN_SILENCE) == LOW) silenced = true;   // BOOT = silence

  String shown = patientOnline ? alarmReason : "OFFLINE";
  bool danger  = (shown != "NORMAL");

  digitalWrite(PIN_GREEN, danger ? LOW : HIGH);
  digitalWrite(PIN_RED,   danger ? HIGH : LOW);
  bool beep = danger && !silenced && ((millis() / 300) % 2 == 0);
  digitalWrite(PIN_BUZZ, beep ? HIGH : LOW);

  if (millis() - lastDraw > 500) {                          // screen every 0.5 s
    lastDraw = millis();
    drawScreen(danger, shown);
  }
}