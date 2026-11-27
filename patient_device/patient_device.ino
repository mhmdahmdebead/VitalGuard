// ===== VitalGuard - Patient device (FINAL) =====
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <MQTT.h>
#include <Wire.h>
#include "MAX30105.h"     // MAX30102 library (SparkFun)
#include "heartRate.h"    // beat detection

// ---- Network + login: kept in secrets.h (NOT on GitHub) ----
#include "secrets.h"
#include "ca_cert.h"
const int PORT = 8883;                        // MQTT over TLS

// ---- SpO2 calibration: SpO2 = SPO2_A - 25 * R ----        // CALIBRATED
const float SPO2_A = 134.0;   // one-point calibration: healthy finger (R = 1.43) -> 98 %

// ---- Pins ----
#define PIN_TEMP    34     // temperature potentiometer
#define PIN_HR_POT  35     // HR potentiometer (demo mode only)
#define PIN_SOS     19     // SOS button
#define MPU         0x68   // MPU6050 I2C address

WiFiClientSecure net;
MQTTClient mqtt(256);
MAX30105 pox;

bool demoMode = false;

// Heart rate + SpO2
int beats[4], beatCount = 0, hr = 0, spo2 = 0;
unsigned long lastBeat = 0;
uint32_t red = 0, irMin, irMax, redMin, redMax;

// Alarms
bool sos = false, fall = false;
unsigned long sosTime = 0, fallTime = 0, freeFallTime = 0, badSince = 0, lastSend = 0;
String lastAlarm = "";

void connectWiFi() {
  WiFi.begin(WIFI_NAME, WIFI_PASS);
  Serial.print("Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println(" OK");
}

void connectMQTT() {
  Serial.print("MQTT (TLS)");
  while (!mqtt.connect("vg-patient1", USER, PASS)) {
    Serial.print(" refused, code ");
    Serial.println(mqtt.returnCode());
    delay(2000);
  }
  Serial.println(" OK");
  mqtt.publish("vitalguard/patient1/status", "online", true, 1);
}

void startNewBeat() {                       // reset min/max for the next heartbeat
  irMin = redMin = 0xFFFFFFFF;
  irMax = redMax = 0;
}

float readTotalG() {                        // total acceleration in g
  Wire.beginTransmission(MPU);
  Wire.write(0x3B);
  Wire.endTransmission(false);
  Wire.requestFrom(MPU, 6);
  int16_t ax = (Wire.read() << 8);  ax |= Wire.read();
  int16_t ay = (Wire.read() << 8);  ay |= Wire.read();
  int16_t az = (Wire.read() << 8);  az |= Wire.read();
  float x = ax / 4096.0, y = ay / 4096.0, z = az / 4096.0;
  return sqrt(x * x + y * y + z * z);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_SOS, INPUT_PULLUP);
  delay(100);

  // Hold SOS while pressing EN -> demo mode
  demoMode = (digitalRead(PIN_SOS) == LOW);
  while (digitalRead(PIN_SOS) == LOW) delay(10);
  Serial.println(demoMode ? "DEMO MODE" : "NORMAL MODE");

  Wire.begin(21, 22);
  if (!pox.begin(Wire, I2C_SPEED_FAST)) Serial.println("MAX30102 not found!");
  pox.setup(0x1F, 4, 2, 400, 411, 4096);    // 6 mA, red + IR, 100 samples/s
  startNewBeat();

  Wire.beginTransmission(MPU); Wire.write(0x6B); Wire.write(0);    Wire.endTransmission(); // wake up
  Wire.beginTransmission(MPU); Wire.write(0x1C); Wire.write(0x10); Wire.endTransmission(); // +-8 g

  connectWiFi();
  net.setCACert(CA_CERT);                   // trust only OUR CA
  mqtt.begin(BROKER, PORT, net);
  mqtt.setKeepAlive(5);
  mqtt.setWill("vitalguard/patient1/status", "offline", true, 1);
  connectMQTT();
}

void loop() {
  mqtt.loop();
  if (WiFi.status() != WL_CONNECTED) connectWiFi();
  if (!mqtt.connected()) connectMQTT();
  unsigned long now = millis();

  // ---------- 1. MAX30102: heart rate + SpO2 ----------
  uint32_t ir = pox.getIR();                // waits for the next sample (100 per second)
  while (pox.available()) { red = pox.getFIFORed(); pox.nextSample(); }   // red of the same moment
  bool finger = (ir > 50000);

  if (!finger) {                            // no finger -> start over
    beatCount = 0; hr = 0; spo2 = 0; lastBeat = 0;
    startNewBeat();
  } else {
    irMin = min(irMin, ir);   irMax = max(irMax, ir);     // track this heartbeat
    redMin = min(redMin, red); redMax = max(redMax, red);

    if (checkForBeat(ir)) {                 // a heartbeat was detected
      float bpm = 60000.0 / (now - lastBeat);
      lastBeat = now;
      if (bpm > 40 && bpm < 180) {          // ignore impossible values
        beats[beatCount % 4] = bpm;
        beatCount++;
        int n = min(beatCount, 4), sum = 0;
        for (int i = 0; i < n; i++) sum += beats[i];
        hr = sum / n;                       // average of the last 4 beats
      }
      // SpO2: ratio of ratios  R = (AC/DC)red / (AC/DC)ir
      if (irMax > irMin && redMax > redMin) {
        float R = ((redMax - redMin) / (float)(redMax + redMin)) /
                  ((irMax  - irMin)  / (float)(irMax  + irMin));
        int est = constrain((int)(SPO2_A - 25 * R), 70, 100);   // CALIBRATED
        spo2 = (spo2 == 0) ? est : (spo2 * 3 + est) / 4;       // smooth
      }
      startNewBeat();
    }
  }

  // ---------- 2. MPU6050: fall = free fall, then impact ----------
  float g = readTotalG();
  if (g < 0.4) freeFallTime = now;                                  // falling
  if (freeFallTime && now - freeFallTime < 1000 && g > 2.5) {       // hit the floor
    fall = true; fallTime = now; freeFallTime = 0;
    Serial.println(">>> FALL DETECTED");
  }
  if (fall && now - fallTime > 30000) fall = false;                 // latch 30 s

  // ---------- 3. SOS button ----------
  if (digitalRead(PIN_SOS) == LOW) { sos = true; sosTime = now; }
  if (sos && now - sosTime > 30000) sos = false;                    // latch 30 s

  // ---------- 4. Values to send ----------
  float temp = 34.0 + analogRead(PIN_TEMP) * 8.0 / 4095.0;
  int hrOut = 0, spo2Out = 0;
  String sensor = "OFF";                                            // no finger
  if (demoMode) {
    hrOut = map(analogRead(PIN_HR_POT), 0, 4095, 40, 180); spo2Out = 98; sensor = "DEMO";
  } else if (finger && beatCount >= 4) {
    hrOut = hr; spo2Out = spo2; sensor = "OK";                      // stable reading
  } else if (finger) {
    sensor = "WAIT";                                                // finger on, measuring
  }

  // ---------- 5. Alarm (problem must last 10 s) ----------
  String problem = "";
  if      (hrOut > 120)                problem = "HR-HIGH";
  else if (hrOut > 0 && hrOut < 50)    problem = "HR-LOW";
  else if (temp > 38.0)                problem = "FEVER";
  else if (temp < 35.0)                problem = "TEMP-LOW";

  if (problem == "")      badSince = 0;
  else if (badSince == 0) badSince = now;

  String alarm = "NORMAL";
  if (sos)                                         alarm = "SOS";
  else if (fall)                                   alarm = "FALL";
  else if (problem != "" && now - badSince >= 10000) alarm = problem;

  if (alarm != lastAlarm) {                         // send only when it changes
    lastAlarm = alarm;
    String msg = "{\"active\":" + String(alarm == "NORMAL" ? 0 : 1) +
                 ",\"reason\":\"" + alarm + "\"}";
    mqtt.publish("vitalguard/patient1/alarm", msg, true, 1);
    Serial.println("ALARM  -> " + msg);
  }

  // ---------- 6. Send vitals every 2 s ----------
  if (now - lastSend >= 2000) {
    lastSend = now;
    String msg = "{\"hr\":" + String(hrOut) + ",\"spo2\":" + String(spo2Out) +
                 ",\"temp\":" + String(temp, 1) + ",\"sig\":\"" + sensor + "\"}";
    mqtt.publish("vitalguard/patient1/vitals", msg);
    Serial.println("Vitals -> " + msg);
  }
}