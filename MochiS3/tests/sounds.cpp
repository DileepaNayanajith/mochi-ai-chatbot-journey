// Host test: c++ -std=c++11 tests/sounds.cpp -o /tmp/sounds-test && /tmp/sounds-test [folder for .wav files]
#include "../src/sounds.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char **argv) {
  static const char *names[SND_COUNT] = {"angry", "sad",    "crying", "disgusted", "laughing", "sulk",  "cheer",
                                         "burp",  "sneeze", "hiccup", "yawn",      "shuffle",  "right", "wrong"};
  for (int rate : {16000, 24000})
    for (int s = 0; s < SND_COUNT; s++) {
      SoundGen g;
      g.start(Sound(s), rate);
      std::vector<int16_t> out;
      int peak = 0, jump = 0, prev = 0;
      while (!g.done()) {
        int v = g.next();
        peak = std::max(peak, abs(v));
        jump = std::max(jump, abs(v - prev));
        prev = v;
        out.push_back(v);
        assert(out.size() < size_t(rate * 3)); // every sound ends, within 3 s
      }
      assert(abs(int(out.size() * 1000 / rate) - int(soundLength(Sound(s)))) <= 2);
      assert(peak > 3000 && peak <= 9000);
      assert(abs(out.front()) < 300 && abs(out.back()) < 700); // no click at the ends
      if (rate == 24000)
        printf("%-10s %4u ms peak %d\n", names[s], soundLength(Sound(s)), peak);
      if (argc > 1 && rate == 24000) {
        FILE *f = fopen((std::string(argv[1]) + "/" + names[s] + ".wav").c_str(), "wb");
        uint32_t bytes = out.size() * 2, h[] = {0x46464952, bytes + 36, 0x45564157, 0x20746d66, 16, 0x00010001,
                                                uint32_t(rate), uint32_t(rate * 2), 0x00100002, 0x61746164, bytes};
        fwrite(h, 1, sizeof(h), f);
        fwrite(out.data(), 2, out.size(), f);
        fclose(f);
      }
    }
  SoundGen g;
  g.start(SND_NONE, 24000);
  assert(g.done() && g.next() == 0);
  puts("sound tests passed");
}
