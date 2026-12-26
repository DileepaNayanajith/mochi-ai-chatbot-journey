# MOCHI's camera

Firmware for an ESP32-CAM (AI-Thinker) that gives MOCHI eyes. MOCHI makes a small
Wi-Fi of its own, the camera joins it, and MOCHI asks for photos. No computer is
involved; each board only needs 5 V power.

1. Copy `../MochiS3/src/link.example.h` to `link.h` in the same folder and set a Wi-Fi
   name and a password (8+ characters). Git ignores `link.h`.
2. Flash both boards: `pio run -t upload` here and in `../MochiS3`.

The small red LED on the back is on while the camera is linked to MOCHI.
The bright white LED comes on by itself when it is dark: for a moment for a photo, and dimmer
during a live view until the view ends. An indoor room at night counts as dark, also with a normal
room light on. The limits are at the top of `src/main.cpp`; `/status`
shows the measured brightness. Over USB, `light` tests the LED.

Over USB, type `photo` in the serial monitor to get a test photo as base64.
