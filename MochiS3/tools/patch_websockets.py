# Gemini sends audio messages of up to ~45 KB, but the arduinoWebSockets
# library hard-codes a 15 KB limit on ESP32. Raise it in the installed copy.
import os
Import("env")
path = os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"),
                    "WebSockets", "src", "WebSockets.h")
if os.path.isfile(path):
    text = open(path).read()
    new = text.replace("WEBSOCKETS_MAX_DATA_SIZE (15 * 1024)", "WEBSOCKETS_MAX_DATA_SIZE (192 * 1024)")
    if new != text:
        open(path, "w").write(new)
        print("patched WebSockets max message size")
else:
    print("WARNING: WebSockets library not found, Gemini audio will not work")
