# 🩺 VitalGuard — Secure IoT Remote Patient Monitoring

VitalGuard monitors a patient's **heart rate, SpO₂, temperature, falls and SOS calls** and alerts a **nurse station** and a **live dashboard** in real time. All traffic over Wi-Fi is **authenticated and encrypted** (MQTT over TLS with our own certificate authority). The security is **proven with Wireshark**, before and after.

> Final project of the **NTI Internet of Things internship** · Mohammed Ebead · November 2026

<p align="center">
  <img src="docs/images/patient_early.jpg" alt="Patient device" height="320">
  <img src="docs/images/nurse_c3.jpg" alt="Nurse station" height="320">
</p>

---

## ✨ Features

- **Heart rate and SpO₂** from a MAX30102 (beat detection + ratio of ratios, one-point calibrated)
- **Fall detection** with an MPU6050 (free fall followed by an impact within 1 s)
- **SOS button** for instant alarms
- **Smart alarms**: vital-sign problems must last 10 s (noise filter); SOS and FALL are instant and latched for 30 s
- **Patient-offline detection** through the MQTT **Last Will**
- **Nurse station**: OLED, red/green LEDs, buzzer, one-button silence that re-arms on a new alarm
- **Node-RED dashboard** with live gauges
- **Security**: one login per device, salted password hashes, TLS 1.2, our own CA, plain port bound to localhost only
- **Demo mode**: hold SOS while pressing EN to drive the heart rate from a potentiometer and show every alarm on demand

## 🏗️ Architecture

```mermaid
flowchart LR
    P["Patient device<br/>ESP32 + MAX30102 + MPU6050<br/>temp pot + SOS"] -- "MQTT/TLS :8883<br/>publish" --> B["Mosquitto broker<br/>own server (PC)"]
    B -- "MQTT/TLS :8883<br/>subscribe" --> N["Nurse station<br/>ESP32-C3 + OLED<br/>LEDs + buzzer"]
    B -- "localhost :1883" --> R["Node-RED<br/>dashboard :1880"]
```

The patient and the nurse never talk directly: the broker decouples them (publish/subscribe). The **patient device decides** whether there is an alarm; every display only shows that decision, so all of them always agree.

## 🔧 Hardware

| Part | Role | Interface |
|---|---|---|
| ESP32 DevKit (CP2102) | Patient device | Wi-Fi |
| ESP32-C3 SuperMini | Nurse station | Wi-Fi |
| MAX30102 | Heart rate + SpO₂ | I²C `0x57` |
| MPU6050 | Fall detection | I²C `0x68` |
| SSD1306 OLED 0.96″ | Nurse display | I²C `0x3C` |
| Potentiometers ×2 | Temperature input, HR in demo mode | ADC |
| LEDs, buzzer + 2N2222, push button | Alarm output, SOS | GPIO |

> The DS18B20 temperature probe failed (no 1-Wire presence pulse on two probes), so temperature is simulated with a potentiometer.

### Patient device wiring (ESP32)

| Connection | Pin | Note |
|---|---|---|
| MAX30102 + MPU6050 | SDA 21 · SCL 22 | Shared I²C bus, 4.7 kΩ pull-ups to 3.3 V |
| Temperature pot | GPIO 34 | ADC1 (ADC2 can't be used while Wi-Fi is on) |
| HR pot (demo mode) | GPIO 35 | ADC1 |
| SOS button | GPIO 19 | Internal pull-up, active LOW |

> ⚠️ The MAX30102 board has **two rows of pins**. Mount it **across the breadboard's centre gap** so that every pin sits in its own strip. If the second row (GND · RD · IRD · INT) lands in a shared rail, the LEDs short to GND and the sensor overheats.

### Nurse station wiring (ESP32-C3 SuperMini)

| Connection | Pin | Note |
|---|---|---|
| OLED | SDA 6 · SCL 7 | |
| Green LED | GPIO 3 | 470 Ω → (3.3 − 2.0) / 470 = 2.77 mA |
| Red LED | GPIO 1 | 470 Ω |
| Buzzer | GPIO 10 | Through a 2N2222 transistor, 1 kΩ base resistor |
| Silence | GPIO 9 | On-board BOOT button |

> The SuperMini needs `WiFi.setTxPower(WIFI_POWER_8_5dBm)` to connect reliably (a known antenna issue).

## 📡 MQTT design

| Topic | Payload | When | Delivery |
|---|---|---|---|
| `vitalguard/patient1/vitals` | `{"hr":76,"spo2":97,"temp":37.0,"sig":"OK"}` | Every 2 s | QoS 0 |
| `vitalguard/patient1/alarm` | `{"active":1,"reason":"FALL"}` | On change | QoS 1, retained |
| `vitalguard/patient1/status` | `online` / `offline` | Connect / Last Will | QoS 1, retained |
| `vitalguard/nurse/status` | `online` / `offline` | Connect / Last Will | QoS 1, retained |

`sig` is the sensor state: `OK`, `WAIT` (finger on, measuring), `OFF` (no finger) or `DEMO`.
Keep-alive is 5 s, so a silent device is reported `offline` after 1.5 × 5 = **7.5 s**.

## 🚨 Alarm logic

| Event | Rule |
|---|---|
| HR < 50 or > 120 bpm | Must last 10 s |
| Temperature < 35.0 or > 38.0 °C | Must last 10 s |
| SOS button | Instant, latched 30 s |
| Fall | Instant, latched 30 s |
| Patient device offline | Last Will after ≈ 7.5 s |
| SpO₂ | **Displayed only**: the sensor is not medically calibrated |

Priority on the nurse display: **SOS › FALL › vital signs** (one reason fits on the OLED).

## 🔐 Security

| Threat | Defense |
|---|---|
| Unknown client reads data or injects a fake "NORMAL" | Authentication: one user per device, `allow_anonymous false` |
| Eavesdropping on Wi-Fi | TLS 1.2 encryption |
| Stolen password replayed | TLS hides the credentials |
| Fake broker (man-in-the-middle) | Boards trust only our CA |
| Tampered messages | AES-GCM integrity tag |

**Before TLS:** Wireshark shows the password and the vitals in plain text.

<img src="docs/images/ws_connect.jpg" alt="Wireshark before TLS: password visible" width="800">

**After TLS:** the `mqtt` filter is empty, and a search for the password finds nothing.

<img src="docs/images/ws_empty.jpg" alt="Wireshark after TLS: mqtt filter empty" width="800">
<img src="docs/images/ws_notfound.jpg" alt="Wireshark after TLS: password not found" width="800">

Negotiated cipher suite: `TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384` (ECDHE key exchange with forward secrecy, RSA authentication, AES-256-GCM encryption and integrity).

## 🚀 Setup

### 1. Broker (Windows)
1. Install [Mosquitto](https://mosquitto.org/download/) and create `C:\vitalguard\`.
2. Create the users (`-c` only for the first one):
   ```bat
   "C:\Program Files\mosquitto\mosquitto_passwd.exe" -c C:\vitalguard\passwd patient1
   "C:\Program Files\mosquitto\mosquitto_passwd.exe" C:\vitalguard\passwd nurse1
   "C:\Program Files\mosquitto\mosquitto_passwd.exe" C:\vitalguard\passwd nodered
   ```
3. Create the certificates: see [`certs/README.md`](certs/README.md).
4. Copy [`server/mosquitto.conf`](server/mosquitto.conf) to `C:\vitalguard\`.
5. Allow port 8883 in the firewall (PowerShell as Administrator), and set your Wi-Fi network profile to **Private**:
   ```powershell
   New-NetFirewallRule -DisplayName "Mosquitto 8883" -Direction Inbound -Protocol TCP -LocalPort 8883 -Action Allow -Profile Any
   ```
6. Run [`server/start_vitalguard.bat`](server/start_vitalguard.bat).

### 2. Node-RED
Install Node-RED and `@flowfuse/node-red-dashboard`, import `server/nodered_flow.json`, and set the broker to `127.0.0.1:1883` with the `nodered` user. The dashboard is at `http://127.0.0.1:1880/dashboard`.

### 3. Boards (Arduino IDE)
Libraries: **MQTT** (Joel Gaehwiler), **SparkFun MAX3010x**, **ArduinoJson**, **Adafruit SSD1306**, **Adafruit GFX**.

In each sketch folder:
1. Copy `secrets_example.h`, rename the copy to **`secrets.h`**, and fill in your Wi-Fi, broker IP and MQTT credentials. `secrets.h` is git-ignored.
2. Paste your `ca.crt` into `ca_cert.h`.
3. Upload:
   - `patient_device/` → **ESP32 Dev Module**
   - `nurse_station/` → **ESP32C3 Dev Module**, with **USB CDC On Boot: Enabled**

## ✅ Validation

| # | Action | Expected on the nurse station |
|---|---|---|
| 1 | No finger | HR/SpO₂ `--`, NO FINGER, green LED |
| 2 | Finger on, still | MEASURING → OK with real values |
| 3 | Temperature > 38 °C for 10 s | ALARM: FEVER, red LED + buzzer |
| 4 | Press BOOT | Buzzer silenced |
| 5 | Press SOS | ALARM: SOS (instant) |
| 6 | Drop the board onto a pillow | ALARM: FALL (instant) |
| 7 | Demo mode, HR pot > 120 for 10 s | ALARM: HR-HIGH |
| 8 | Unplug the patient | ALARM: OFFLINE after ≈ 7.5 s |

<p align="center">
  <img src="docs/images/fall.jpg" alt="Fall detected" height="300">
  <img src="docs/images/final_ok.jpg" alt="Final readings" height="300">
  <img src="docs/images/dashboard.jpg" alt="Node-RED dashboard" height="300">
</p>

## 🔭 Future work

- A calibrated medical-grade sensor, so SpO₂ can trigger alarms
- Per-topic ACLs (the patient can only publish, the nurse can only read)
- Mutual TLS (a client certificate per device)
- Post-quantum TLS (hybrid key exchange with ML-KEM)
- Multiple patients, a history database and mobile push alerts
- A real wearable: battery, enclosure, wrist-worn accelerometer

## 📁 Repository structure

```
VitalGuard/
├── patient_device/     ESP32 sketch, ca_cert.h, secrets_example.h
├── nurse_station/      ESP32-C3 sketch, ca_cert.h, secrets_example.h
├── server/             mosquitto.conf, start_vitalguard.bat, Node-RED flow
├── certs/              how to create the CA and server certificates
└── docs/               presentation (PDF) and images
```

## 📄 Presentation

The full project story, including the problems we solved: [`docs/VitalGuard_presentation.pdf`](docs/VitalGuard_presentation.pdf)

## ⚠️ Disclaimer

This is an educational prototype, **not a medical device**. Its sensors are not clinically calibrated.

## License

[MIT](LICENSE) © 2026 Mohammed Ebead
