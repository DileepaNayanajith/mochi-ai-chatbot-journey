# Mochi S3 • XiaoZhi desktop companion

A standalone PlatformIO (Arduino) project for the MOCHI desktop robot. It runs on an ESP32-S3 Zero with 4 MB flash and 2 MB QSPI PSRAM. Open this folder in VS Code, not the parent repository.

MOCHI talks through Google Gemini Live (Sinhala and English) or the free XiaoZhi cloud (xiaozhi.me, English), using a push button or the wake word "Jarvis". It shows its emotions with OLED eyes and a pan/tilt head.

## Final wiring

| Part | Signal | ESP32-S3 Zero GPIO | Notes |
|---|---|---|---|
| SH1106 1.3" OLED 128x64 | SDA / SCL | 5 / 6 | I2C address 0x3C, VCC 3V3 |
| PCA9685 servo driver | SDA / SCL | 5 / 6 | I2C address 0x40, 50 Hz, VCC 3V3, OE to GND |
| PCA9685 CH0 | Tilt servo | n/a | Head up/down |
| PCA9685 CH1 | Pan servo | n/a | Head rotation (left/right) |
| INMP441 microphone | BCLK (SCK) | 8 | VDD 3V3 |
| | WS | 9 | |
| | SD | 11 | |
| | L/R | GND | Left slot |
| MAX98357A amplifier | BCLK | 12 | VIN external 5 V |
| | LRC | 13 | |
| | DIN | **4** | Moved from GPIO14 to GPIO4 |
| Momentary push button | One leg | 10 | Other leg to GND. Internal pull-up, active LOW, 40 ms debounce (hold to talk) |

All pins are defined in one place, `src/pins.h`.

### Power

- Power the PCA9685 V+ and the MAX98357A VIN from an external regulated 5 V supply. 5 V 3–4 A is a good starting point for two MG90S servos plus the amplifier.
- Join the external supply ground to the ESP32 ground. Never power the servos from the ESP32's 3V3 pin, the USB board supply or a GPIO.
- Use 3.3 V pull-ups on the I2C bus. Keep the microphone away from the motors and the speaker.
- Connect a 4 Ω speaker between the amplifier's + and − terminals only.

## Build and flash

PlatformIO comes with the VS Code extension. Its CLI is at `~/.platformio/penv/bin/pio`.

```bash
cd MochiS3
pio run                      # compile
pio run -t upload            # flash (auto-detects /dev/cu.usbmodem*)
pio device monitor -b 115200 # serial monitor
```

If the USB port disappears, hold BOOT, tap RESET, then release BOOT. Host-side gesture tests:

```bash
c++ -std=c++11 tests/motion.cpp -o /tmp/mochi-test && /tmp/mochi-test
```

## "Jarvis" wake word (default build)

The default PlatformIO environment, `mochi_ww`, runs on the newer Arduino core (pioarduino, ESP-IDF 6.1). It uses Espressif's offline esp-sr WakeNet model `wn9_jarvis_tts`.

1. Flash the model once per board. It goes into the `model` partition at 0x300000 (see `partitions_ww.csv`):
   ```bash
   tools/flash_wakeword_model.sh /dev/cu.usbmodem12201
   ```
   The script downloads the model from github.com/espressif/esp-sr, packs it into `srmodels.bin` and writes it with esptool. The model is not stored in this repository.
2. Build and upload as usual (`pio run -t upload`). On boot the serial log shows `WAKE: wn9_jarvis_tts ready, word 'Jarvis' …`.
3. Say **"Jarvis"**. MOCHI blips, its eyes pop open and its head lifts, and it starts listening hands-free. XiaoZhi's server detects when you stop talking (`listen` mode `auto`), then MOCHI replies with its usual emotions and gestures. If nothing is heard within 9 s, the turn ends.
4. The push button still works exactly as before. Pressing it during a wake-word turn ends that turn.
5. Tuning: the threshold is 0.50 (`WAKE_THRESHOLD`); the model's own 0.627 missed accented or slow pronunciations. `wakethr 0.60` gives fewer false wakes, `wakethr 0.45` makes it easier. `wakegain 4` sets the extra mic gain used for wake detection. `waketest` toggles a mode that counts detections and shows the mic level without starting a conversation. Detection runs in its own task, so it also works while XiaoZhi is reconnecting.

Notes:
- Wi-Fi TX power is set to 15 dBm. At the full 20 dBm, this board's antenna dropped most TCP connections on the new core; `nettest` and `txpower <quarter-dBm>` help diagnose this.
- A custom "Hi Zibo" phrase would need its own trained model; it is not included.
- The older button-only build is still available: `pio run -e mochi -t upload`.

## Wi-Fi and secrets

Copy `src/secrets.example.h` to `src/secrets.h` and fill in a **2.4 GHz** network:

```c
#define WIFI_NAME "your-ssid"
#define WIFI_PASS "your-password"
#define GEMINI_API_KEY "your-key"   // optional, enables Sinhala
```

Git ignores `src/secrets.h`. Never commit it, and never share a firmware image built with it. If `WIFI_NAME` is empty and no Wi-Fi was saved over USB, the robot boots in serial demo mode.

### Settings over USB (no rebuild)

Customers use [printpro3d.lk/flash](https://printpro3d.lk/flash), which installs the firmware and sends these serial commands (115200):

- `setup` prints one line, `SETUP {"fw":…,"ssid":…,"gemini":true|false,"wifi":true|false}`. The password and key are never printed.
- `setup {"ssid":"…","pass":"…","gemini":"…"}` checks and saves the settings in NVS, then restarts. Leave `gemini` out to keep the saved key.

Saved settings win over `src/secrets.h`. **A firmware image for customers must be built with an empty `src/secrets.h` and `src/link.h`** (copy the example files unchanged). `docs/mochi-flash.md` in the store repository has the release steps.

## Google Gemini brain (Sinhala + English)

With a `GEMINI_API_KEY` in `src/secrets.h` ([create one here](https://aistudio.google.com/apikey)), the default build connects straight to the Gemini Live API. Without a key it uses XiaoZhi.

- Model: `gemini-4-live`, chosen because its free tier lists no daily request limit (`gemini-live-1` allows 20 requests a day). Override with `#define GEMINI_MODEL` or `GEMINI_VOICE` in `src/secrets.h`.
- **Volume by voice:** say "set volume 80", "louder" or "quieter". The scale is 0-100 (100 = loudest, 40 = the old default) and the level is saved. XiaoZhi calls `self.audio_speaker.set_volume`, Gemini calls `set_volume`; the serial `volume` command still takes the raw percent (10-300) and also prints the 0-100 level.
- **Phone page (games and live camera):** say "let's play a game" (or send `game` on serial) and scan a code on MOCHI's screen. See "Phone page" below. Tools: `self.robot.play_game` (XiaoZhi), `play_game` (Gemini).
- Gemini calls `react` and `look` for eyes and head movement. The button, continuous chat and "Jarvis" use the same controls with both brains.
- **Switching AI:** tap the button three times quickly (within 1.5 s) to change between Gemini and XiaoZhi. You can also ask by voice, or send `brain gemini` / `brain xiaozhi`. No restart is needed, the choice is saved, and the screen shows `GEMINI READY` or `XIAOZHI READY`. `taps 3` simulates the three taps for testing.
- After 10 idle minutes it stops reconnecting. Say "Jarvis" or press the button to wake it.
- On the free tier, Google may use conversations to improve its products.
- The key is compiled into the firmware image, so do not share a built `.bin`.
- `tools/patch_websockets.py` raises the WebSockets library's 15 KB message limit during the build.

## Reminders, countdowns and birthdays

Ask by voice, with either AI:

- "Remind me in 10 minutes to drink water", "Remind me every day at 8 in the morning to take my medicine" (once, daily or weekly)
- "Start a 5 minute countdown": the time left shows on the screen, alternating with the eyes
- "Amma's birthday is March 5": announced every year at 09:00, or when MOCHI is next on that day
- "What are my reminders?", "Cancel the bank reminder", "What time is it?"

When something is due MOCHI rings, moves and shows it on the screen. Gemini also says it, in the language it was saved in.
XiaoZhi's server does not accept text to speak, so there the alert is the ring and the screen only. Press the button to stop
an alert. A birthday plays the whole Happy Birthday tune first (about 10 s), then only its first line on the later rings;
the button stops it mid-song. The bottom right corner of the screen shows the clock, or the time left.

- Up to 20 items, kept in flash through restarts. MOCHI must be on, and needs Wi-Fi once after power-on to set its clock.
- Reminders missed while off are still announced up to 12 hours late; countdowns up to 10 minutes.
- The screen font has no Sinhala letters, so Sinhala text is spoken (Gemini) but not shown.
- The time zone is Sri Lanka (`TZ_OFFSET_MIN` in `src/planner.h`).
- Serial test: `song` (the birthday tune), `tool start_countdown {"seconds":10}`, `tool list_plans`, `tool cancel_plan {"id":1}`.
- Date logic test: `c++ -std=c++11 tests/planner.cpp -o /tmp/planner-test && /tmp/planner-test`

## Focus timer and dance mode

Both start by voice or from the phone page (Focus and Dance), and end a continuous chat so MOCHI does not keep listening.

- **Focus timer:** "Start a focus timer", "45 minutes study and 10 minutes break". 25/5 minutes and 4 rounds if nothing is said.
  While you study MOCHI makes no noises or glances and shows the time left. It rings and says when each break and each
  new round starts. Your own reminders still ring. It needs the clock (Wi-Fi once after power-on), and a restart ends it.
- **Dance mode:** "Dance!" and play a song nearby. MOCHI needs about 4-5 seconds to find the beat, then moves its head and
  eyes to it, with another move every 8 beats. It stops at a button press, "stop dancing", 25 s without music or after 15 minutes.
  Songs with drums work best; slow songs without any bass or drums may not be found.
- Everything runs on MOCHI (`src/beat.h`, `src/dance.h`); the music is not sent anywhere.
- Serial test: `tool dance {"action":"start"}`, `tool focus_timer {"action":"start"}`, `focus skip` (ends the round in 3 s), `tap`
  (a button tap without the button). Beat test: `c++ -std=c++11 -O2 tests/beat.cpp -o /tmp/beat-test && /tmp/beat-test`

## Moods, sulking and funny moments

- **Moods with their own noise and head movement:** angry, sad, crying, disgusted and laughing. The AI picks them from the
  conversation. A noise never plays while MOCHI listens, and
  with XiaoZhi it usually comes right after the reply, so it does not delay the voice.
  The noises are synthesized (`src/sounds.h`) and follow the voice volume.
- **Sulking:** annoy MOCHI twice within 2 minutes and it turns its head away and sulks. Annoying means being rude to it, or
  pressing the button 5 times within 10 s. Say something kind or sorry to cheer it up; if it was annoyed again while
  sulking, it needs one more kind act each time (at most 3). Left alone, it calms down after 3 minutes. It still answers,
  shows reminders and plays while sulking. A short list of clear phrases in `src/fun.h` decides what is rude or kind;
  Gemini can also report it with a tool. XiaoZhi has no such tool, because each tool call makes its reply slower.
- **Funny moments:** burp, sneeze, hiccup and yawn. Ask for one, or wait: after about every second conversation MOCHI does
  one by itself, 1.5 to 4 minutes later, only between 08:00 and 21:00.
- Tool: `treated` (Gemini).
- `trace` prints every XiaoZhi message, and `ask <short text>` sends a typed question.
- Serial test: `crying`, `laughing`, `disgusted`, `burp`, ... (any gesture name), `rude`, `kind`.
- Logic tests: `c++ -std=c++11 tests/play.cpp -o /tmp/play-test && /tmp/play-test`, and the same for `tests/sounds.cpp`
  (give it a folder to also write the noises as .wav files).

## Startup self-test (serial monitor, 115200)

On every boot the firmware prints:

1. The chip, flash, PSRAM and heap sizes.
2. An I2C scan, then `SH1106 0x3C=OK PCA9685 0x40=OK`.
3. `SPEAKER test tone played` after a short two-note chime.
4. `MIC test 1000 ms: dc=… rms=… peak=…`. The RMS rises when you speak; `SILENT` means you should check the SD wire and L/R.
5. A Wi-Fi scan saying whether the configured SSID is visible, then the XiaoZhi connection status.

Serial commands: `help`, `status`, `scan`, `mic` (3 s live level meter), `tone`, `volume 10-300` (speech volume in percent, saved; default 120, peaks are soft-limited), `arm`, `disarm`, `servotest` (slow ~30° pan swing and small tilt, then neutral), `chtest` (moves PCA9685 channels 0-3 one at a time to find the wiring), any gesture name, `look left|right|up|down|center|up_left|up_right|down_left|down_right`, `lookdemo` (smooth combined pan+tilt loop), `talk` / `send` (push-to-talk without the button), `chat` (start or stop a continuous chat), `reboot`, `forget` (new XiaoZhi identity).

## Servo safety

- Servo outputs are **off by default**: the PCA9685 sends no pulses and the servos stay limp.
- Before enabling them, remove the servo horns or check that the head can move freely about ±44° pan and ±26° tilt. Then send `arm`. The setting is saved in NVS, and `disarm` switches the outputs off again.
- On arming, both servos go to neutral (about 1.5 ms). All motion is eased and rate-limited (at most 7 ticks per 20 ms) and clamped to ±100 ticks pan and ±60 ticks tilt. There are no full-range sweeps.
- If a servo moves the wrong way, flip `PAN_SIGN` or `TILT_SIGN` (defaults 1 and -1 for MOCHI's mounting) with `-DPAN_SIGN=…` / `-DTILT_SIGN=…` build flags.
- Cut the power immediately if you hear buzzing or the head binds.

## XiaoZhi cloud

1. Boot with Wi-Fi configured. The firmware syncs time over NTP, then POSTs device info to `https://api.tenclass.net/xiaozhi/ota/`.
2. If the device is not yet bound, a 6-digit **activation code** appears on the OLED and on serial (`ACTIVATION CODE: …`). Add the device with that code in your account at https://xiaozhi.me. The firmware polls `…/ota/activate` (v1) until binding completes.
3. The firmware then opens the WebSocket (protocol v1, `Authorization: Bearer <token>`, `Device-Id`, `Client-Id`). It sends `hello` with 16 kHz mono Opus at 60 ms frames and accepts 16 or 24 kHz downlink.
4. Press and hold the button while speaking (15 s limit): the eyes switch to listening. Release it to send; the eyes switch to thinking until the reply. A short tap (under 0.6 s) starts a **continuous chat**: MOCHI beeps, listens, answers, then listens again by itself. Tap again at any time (also while it speaks) to stop, or say goodbye ("bye", "bye-bye", "goodbye", "good night", "see you", "බායි", "ගිහින් එන්නම්", "සුබ රාත්‍රියක්"): MOCHI answers the goodbye, then beeps and stops listening (if no reply starts within 8 s it stops anyway). It also stops after 30 s without speech. It does not listen while it is speaking. Each press edge is one action, with a 300 ms guard against bounces. Pressing while MOCHI speaks interrupts it. Serial shows `BUTTON pressed` / `BUTTON released`.
5. Reconnection: Wi-Fi auto-reconnects, and the WebSocket retries every 4 s with heartbeat pings. A missing server hello times out after 10 s. After 4 failed attempts the OTA configuration is fetched again, with backoff from 10 s up to 5 minutes.

This firmware uses only the WebSocket transport. If the OTA response has no `websocket` section, the display shows `NEED WSS V1`. That means the account or service only offered MQTT/UDP; check the device's settings on xiaozhi.me.

## Emotional reactions

The AI decides the reactions; there is no keyword matching. There are two inputs:

- **`llm` emotion events** that the XiaoZhi server sends with each reply (for example `happy`, `sad`, `laughing`, `crying`, `loving`, `shocked`, `thinking`, `confused`, `sleepy`). They are mapped to gestures in `src/motion.h`.
- **MCP tool calls.** The device advertises these tools to the cloud LLM:
  - `self.robot.react(gesture)`, where gesture is one of: neutral, happy, excited, sad, angry, surprised, curious, confused, thinking, listening, speaking, sleepy, love, nod, shake, crying, laughing, disgusted, sulky, burp, sneeze, hiccup, yawn.
  - `self.robot.look(direction)`, where direction is left, right, up, down, center, up_left, up_right, down_left or down_right. The movement is bounded. The head keeps looking that way until another look command (say "look center" / "look straight"), a new gesture, or 60 s.

Each reaction (pose, eyes and any look direction) is held while MOCHI speaks, with a gentle talking bob, and lingers 1.5 s after speech ends; a new button press clears it. If an emotion event arrives within 3 s of an MCP gesture, it changes only the eyes, so a deliberate nod or shake is not cancelled. The conversation states drive the base animation automatically: listening while you hold the button, thinking after release, speaking during TTS, and idle with occasional small glances. After 5 idle minutes MOCHI gets sleepy.

Suggested agent role text for xiaozhi.me:

> You are Mochi, a small desktop robot companion with a moving head and expressive eyes. Reply briefly and warmly. Before or while replying, call self.robot.react once with the gesture that fits the emotional meaning of the conversation: celebrate good news with excited or happy, comfort bad news with sad, nod when you agree and shake when you disagree, use thinking, curious or confused when appropriate. When asked to look somewhere, call self.robot.look.

Things to try: "I passed my exam!" (excited/happy plus a congratulation), "I had a very bad day" (sad: the head lowers slowly), "Do you agree with me?" (nod or shake), "Look left."

## Files

| File | Purpose |
|---|---|
| `src/pins.h` | Final GPIO map |
| `src/motion.h` | Pure gesture keyframes, easing, limits, emotion mapping (host-tested) |
| `src/face.h` | OLED eyes and PCA9685 servo task, I2C scan, servo arming |
| `src/main.cpp` | Audio self-test, XiaoZhi OTA/activation/WebSocket/MCP, push-to-talk, wake-word turns |
| `src/play.h`, `src/fun.h` | Temper rules (host-tested), and their connection to the robot |
| `src/sounds.h`, `src/sfx.h` | Synthesized noises (host-tested) and the task that plays them |
| `src/audio.h` | I2S mic/speaker wrapper (legacy driver on Arduino 2, i2s_std on Arduino 3+) |
| `src/wakeword.h` | esp-sr WakeNet "Jarvis" detector |
| `partitions_ww.csv`, `tools/flash_wakeword_model.sh` | Flash layout and model flasher for the wake-word build |
| `src/gemini.h`, `tools/patch_websockets.py` | Gemini Live client and the library patch it needs |
| `src/roots.h` | Public CA certificates for TLS |
| `tests/motion.cpp` | Host unit tests for gestures (`play.cpp`, `sounds.cpp`, `planner.cpp` for the rest) |

## Known limits

- Wake word is "Jarvis" only (no custom phrase yet), no echo cancellation (so the wake word is not listened for while MOCHI speaks), no MQTT/UDP transport, no firmware OTA download.
- Sinhala needs the Gemini brain; XiaoZhi was tested in English only.
- Audio goes to Google or XiaoZhi, depending on the active brain.

## Camera (ESP32-CAM, `../MochiCam`)

MOCHI makes its own Wi-Fi (`src/link.h`, copied from `src/link.example.h`) and the camera
board joins it, so photos need no computer and no home network.

- **"Take a photo of me"**: 3-2-1 on the screen, a shutter sound, then the photo on the
  screen for 9 seconds. The photo stays on the two boards.
- **"What do you see?"**: the photo is sent, encrypted, to the AI in use (XiaoZhi's vision
  service, or Google's Gemini picture model), which needs internet. Allow 3 to 10 seconds.
- Serial: `photo` (with countdown), `camera` (at once).
- An empty `LINK_NAME` switches the camera off.

## Phone page: games and live camera

Say "let's play a game". Two codes take turns on the screen:

- **Hotspot phone:** opens the page (`http://<MOCHI's IP>` or `http://mochi.local`) on a phone on the home
  Wi-Fi, or on the phone that is MOCHI's hotspot.
- **Any other phone:** joins MOCHI's own Wi-Fi (`src/link.h`), where the page opens by itself
  (`http://192.168.4.1`). This also works with no home Wi-Fi and no internet.

The page has chess (easy, medium, hard, take back; rules and player in `src/chess.h`, on MOCHI itself),
tic-tac-toe, rock-paper-scissors and the live camera. Live pictures stay on the Wi-Fi and never go to an AI;
they pause while anyone talks and stop after 5 minutes. The page has no password of its own: anyone on MOCHI's
Wi-Fi or on the home Wi-Fi can open it and see the camera.

MOCHI reacts to the game with its face, head and noises, and the page shows the same feeling with a short line:
captures, checks, blocked lines, a move that helps or hurts it, winning, losing and taking a move back. After 25
seconds without a move it looks at you, and after 50 it yawns. A move ends the continuous chat, so listening does
not hide the reactions; say "Jarvis" or hold the button to talk during a game. It speaks at the end of a game and when a queen is
taken (one short AI reply each). The rules are in `chessFeel()`, `tttMove()` and `rpsPlay()` in `src/game.h`.

Without the home Wi-Fi MOCHI looks for it every 4 seconds for half a minute, then every 20 seconds.
Serial tests: `get /chess` (any address of the page), `live` (pictures in 5 seconds), `offline` / `online` (pretend the home Wi-Fi is gone).
Chess tests: `c++ -std=c++11 -O2 tests/chess.cpp -o /tmp/chess-test && /tmp/chess-test`.
