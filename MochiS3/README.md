# Mochi S3 • push to talk
Standalone PlatformIO Arduino project. Open this folder, not the parent repository. Targets the 4 MB flash / 2 MB QSPI PSRAM S3 Zero. Do not reuse the ST7789 wiring from the parent project.

## Bring-up
1. With power disconnected, wire the I2C devices first. Remove servo horns before applying power. Keep the head free to move. Boot centers both outputs near 1500 µs. Check mechanical clearance before attaching the head.
2. Install PlatformIO IDE and Git. Build with PlatformIO or `pio run`. Upload with `pio run -t upload`. If USB is missing, hold BOOT while tapping RESET, then release BOOT. Reset after uploading.
3. With no secrets file, open the serial monitor at 115200, newline mode. Check SH1106=1 PCA9685=1. Send happy, sad, surprised, curious, shake, nod or neutral individually. Both axes return to center. Reverse tilt mechanically if necessary. Stop power if there is binding or buzzing.
4. Copy src/secrets.example.h to src/secrets.h. Enter 2.4 GHz Wi-Fi credentials locally. Rebuild and upload. Do not share the secrets file or the firmware containing it.
5. Allow NTP and HTTPS. If a pairing code appears, bind it in your xiaozhi.me account. Wait for HOLD TO TALK. Hold touch while speaking (15 s limit), release for the reply. Audio goes to the cloud. English is the initial test language. Sinhala recognition is unverified.
6. Suggested agent instruction — “You are Mochi. Reply briefly. Use self.robot.react once before a reply when appropriate. Celebrate good news with happy, acknowledge disappointment with sad, use curious for uncertainty, nod for agreement and shake for disagreement. Stay neutral when unsure.” Try “I passed my exam” and “I didn't pass my exam.” Check the serial reaction codes against src/motion.h. Gestures use the cloud's emotion or tool choice. No keyword guessing.
7. Host check from this folder — `c++ -std=c++11 tests/motion.cpp -o /tmp/mochi-test && /tmp/mochi-test`.

## Wiring
|Part|Connections|
|---|---|
|SH1106 128x64 0x3C and PCA9685 0x40|SDA 5, SCL 6, logic VCC 3V3, GND common|
|PCA9685|OE low, V+ external regulated 5 V. CH0 pan, CH1 tilt. Brown GND, red V+, orange signal for typical MG90S (verify markings).|
|INMP441|VDD 3V3, GND and L/R to ground, SCK 8, WS 9, SD 11|
|TTP223|3V3, GND, OUT 10, momentary active high|
|MAX98357A|VIN external 5 V, GND, BCLK 12, LRC 13, DIN 14. Use default enabled breakout setting. Connect 4 Ω speaker between + and − only.|
|ESP32-S3 Zero|USB-C power. Join external supply ground to ESP ground. Keep external +5 V separate from USB board supply.|

Size the external supply for both servo stall currents plus amplifier load (5 V 4 A is a starting point). Route power directly to loads. Do not power servos from GPIO, USB board or 3V3. Use 3.3 V I2C pullups. Keep microphone away from motors and speaker.

## Scope
Independent XiaoZhi protocol client, not the upstream ESP-IDF image. Uses HTTPS OTA configuration only (no firmware downloads), activation v1, TLS WebSocket v1, mono Opus, 16 kHz capture, 16/24 kHz playback, legacy MCP and llm.emotion. No MQTT/UDP, wake word or echo cancellation. NEED WSS V1 means the service did not provide a compatible endpoint. OTA ERROR indicates bootstrap failure. Check serial HTTP code, time and CA trust. roots.h contains selected public CA certificates from the system trust store. Cloud availability, account eligibility, gesture tool calls and live hardware operation require device testing.
