# Voice and firmware experiments

## JARVIS

The text experiment here accepts Sinhala text and returns Sinhala text. The
separate JARVIS PC prototype uses microphone capture, OpenAI transcription and
speech output, and Gemini for replies. Its documentation describes an
allowlisted set of desktop actions. An integration with the local text
experiment would need a Sinhala speech recognizer and a Sinhala speech
synthesizer around the text pipeline. The reported text timings do not include
those stages.

## Mochi firmware

The public journey repository documents the push-to-talk prototype. The
separate firmware line already includes direct Gemini Live audio streaming
and local Sinhala Whisper transcription. The newer local firmware snapshot
also contains ESP32-C3 SuperMini PlatformIO targets for SH1106 and SSD1306
displays, a touch-activated server audio path for the C3, and an ESP32-S3
WakeNet path with follow-up turns in a single Gemini session. These are source
observations and have not been validated on hardware for this branch.

## XiaoZhi

The separate upstream XiaoZhi server checkout has a local dependency
experiment. The working requirements file omits `vosk==0.3.45`, while its
backup retains the upstream pin. The reason for the change and any effect on
speech recognition are unverified.
