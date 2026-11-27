@echo off
REM Starts the VitalGuard server: Mosquitto broker + Node-RED
start "Mosquitto" "C:\Program Files\mosquitto\mosquitto.exe" -c C:\vitalguard\mosquitto.conf -v
timeout /t 2 >nul
start "Node-RED" cmd /k node-red
