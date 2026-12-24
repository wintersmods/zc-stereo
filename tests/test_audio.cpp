// g++ -std=c++17 -o /tmp/test_audio test_audio.cpp && /tmp/test_audio
#include <cassert>
#include <cstdio>
#include <vector>
#include "../helper/audio.h"
static float run(Level& l, float amp, float secs) {  // loudest output of a tone played for that long
  float top = 0; static double t = 0;
  for (int n = int(secs * 100); n; n--) {
    float b[960]; for (int i = 0; i < 480; i++, t++) b[i * 2] = b[i * 2 + 1] = float(amp * sin(t * 0.0576));
    l.process(b, 480); for (float x : b) top = std::fmax(top, std::fabs(x));
  }
  return top;
}
int main() {
  // captured after the volume: 0.8 arrives as 0.0008 and must come out as 0.8, after a second of listening
  { Level l; l.settle(.4f); assert(run(l, .8f, .3f) == 0); assert(run(l, .0008f, .9f) == 0); float o = run(l, .0008f, 1); assert(l.mode == Level::After && std::fabs(o - .8f) < .01f); }
  // captured before the volume: unchanged from the first block after settling
  { Level l; l.settle(.4f); assert(run(l, .8f, .39f) == 0); float o = run(l, .8f, .1f); assert(l.mode == Level::Before && std::fabs(o - .8f) < .01f);
    assert(run(l, 0, 60) == 0 && l.mode == Level::Before); }
  // a quiet start read the wrong way never gets louder than full level, and corrects itself
  { Level l; run(l, .0005f, 2); assert(l.mode == Level::After); assert(run(l, .001f, .05f) <= 1); assert(run(l, .5f, .05f) <= .51f && l.mode == Level::Before); }
  // someone moves the player's slider: no blast, then right again
  { Level l; run(l, .0008f, 2); assert(run(l, .6f, .3f) <= 1); run(l, .0008f, 6); float o = run(l, .0008f, .2f); assert(std::fabs(o - .8f) < .01f); }
  { Level l; assert(run(l, 0, 30) == 0 && l.mode == Level::Unknown); }
  { Level l; float b[4] = {NAN, INFINITY, 0, 0}; l.process(b, 2); for (float x : b) assert(x == 0); }
  // subwoofer: low notes pass, voices don't, both sides count, full level can't overshoot
  auto sub = [](double hz, float left, float right) {
    Subwoofer s; std::vector<float> in(RATE * 2), out(RATE); float top = 0;
    for (int i = 0; i < RATE; i++) { const double v = sin(6.283185307 * hz * i / RATE); in[i * 2] = float(left * v); in[i * 2 + 1] = float(right * v); }
    s.process(in.data(), out.data(), RATE); for (int i = RATE / 2; i < RATE; i++) top = std::fmax(top, std::fabs(out[i]));
    return top;
  };
  assert(sub(35, 1, 1) > .9f && sub(35, 1, 1) <= 1); assert(std::fabs(sub(90, 1, 1) - .5f) < .02f); assert(sub(400, 1, 1) < .01f); assert(std::fabs(sub(35, 1, 0) * 2 - sub(35, 1, 1)) < .01f);
  // ring: wraps at the right place, picks one side, restarts from the beginning
  std::vector<char> m(STREAM_BYTES); Stream s; s.open(m.data()); auto* h = (StreamHeader*)m.data(); auto* r = (float*)(h + 1);
  std::vector<float> d(2000); int n = 0;
  while (n < RING + 1500) { for (int i = 0; i < 1000; i++) d[i * 2] = float(n + i), d[i * 2 + 1] = -1; s.write(d.data(), 1000, 2); n += 1000; }
  assert(h->written == int64_t(n) * 4); for (int i = n - 20000; i < n; i++) assert(r[i % RING] == float(i));
  s.stop(); assert(h->written == 0); s.write(d.data(), 10, 2); assert(h->written == 40 && r[0] == d[0]);
  puts("audio checks passed");
}
