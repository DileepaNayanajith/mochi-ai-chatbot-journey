# Small MOCHI

ESP32-C3 SuperMini, 0.96" SSD1306 OLED and TTP223 touch sensor. Based on Dileepa's KeychainEye sketch. Customers install it from [printpro3d.lk/flash](https://printpro3d.lk/flash).

| Part | Pin |
|---|---|
| OLED SDA / SCL | 4 / 5 |
| TTP223 I/O | 3 |
| VCC / GND | 3.3 / G |

Other wirings work too. The screen is searched for at start, and the first free pin that goes from low to high becomes the touch sensor. GPIO 2, 8 and 9 cannot be used for touch, and waking from standby needs GPIO 0 to 5.

- **Tap:** next face for 4 seconds. A tap also leaves a photo, or turns the screen back on.
- **Hold 1.2 s:** shows MOCHI's Wi-Fi name and password, made once for each robot.
- **Phone page:** join that Wi-Fi and open http://192.168.4.1 to pick a face, send a photo or turn the screen off.

```bash
pio run -t upload
c++ -std=c++17 -Itests/mock tests/logic.cpp -o /tmp/mochi-mini-test && /tmp/mochi-mini-test
```
