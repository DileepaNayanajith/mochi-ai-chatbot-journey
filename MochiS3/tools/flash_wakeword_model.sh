#!/bin/bash
# Downloads Espressif's "Jarvis" WakeNet model from esp-sr, packs it into
# srmodels.bin and writes it to the "model" partition (0x300000) of the
# mochi_ww build. Usage: tools/flash_wakeword_model.sh [/dev/cu.usbmodemXXXX]
set -euo pipefail
MODEL=${MODEL:-wn9_jarvis_tts}
REF=${ESP_SR_REF:-master}
PORT=${1:-$(ls /dev/cu.usbmodem* 2>/dev/null | head -1)}
cd "$(dirname "$0")/.."
WORK=.pio/wakeword
rm -rf "$WORK" && mkdir -p "$WORK/models/$MODEL"
BASE=https://raw.githubusercontent.com/espressif/esp-sr/$REF/model
for f in _MODEL_INFO_ wn9_data wn9_index; do
  curl -fsSL "$BASE/wakenet_model/$MODEL/$f" -o "$WORK/models/$MODEL/$f"
done
curl -fsSL "$BASE/pack_model.py" -o "$WORK/pack_model.py"
python3 -I "$WORK/pack_model.py" -m "$WORK/models" -o srmodels.bin
ls -l "$WORK/models/srmodels.bin"
PIO=${PIO:-$HOME/.platformio/penv/bin/pio}
"$PIO" pkg exec -p tool-esptoolpy -- esptool.py --chip esp32s3 --port "$PORT" \
  write_flash 0x300000 "$WORK/models/srmodels.bin"
