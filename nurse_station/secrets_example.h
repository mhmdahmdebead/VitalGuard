// ===== secrets_example.h =====
// 1. Copy this file and rename the copy to  secrets.h  (same folder).
// 2. Fill in your own values.
// 3. secrets.h is listed in .gitignore, so it is never uploaded.
#pragma once

const char* WIFI_NAME = "YOUR_WIFI_NAME";      // 2.4 GHz network
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";
const char* BROKER    = "192.168.1.4";         // IP of the PC running Mosquitto
const char* USER      = "nurse1  ";              // MQTT user (created with mosquitto_passwd)
const char* PASS      = "YOUR_MQTT_PASSWORD";
