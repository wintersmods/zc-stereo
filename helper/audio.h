// Parts without any Windows calls, so that they can be tested anywhere.
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

constexpr int RATE = 48000;
constexpr int SPEAKERS = 5;                 // front left, front right, rear left, rear right, subwoofer
constexpr int RING = 48 * 1024;             // samples kept per speaker, about a second

// Layout of a live stream as CSP reads it. Same as in its own Mumble and web browser helpers:
// github.com/ac-custom-shaders-patch/acc-lua-internal, AcTools.Extra.MumbleClient/UnityEngine/AudioSource.cs
struct StreamHeader {
  uint32_t rate, channels, format, bufferSize, targetGap, pad;
  volatile int64_t written;                 // bytes since the start of the stream, 0 while there is no sound
  uint32_t reserved[8];
};
static_assert(sizeof(StreamHeader) == 64 && offsetof(StreamHeader, written) == 24);
constexpr int STREAM_BYTES = sizeof(StreamHeader) + RING * sizeof(float);

class Stream {
  StreamHeader* h = nullptr;
  int pos = 0;
public:
  void open(void* memory) {
    h = static_cast<StreamHeader*>(memory);
    h->written = 0;
    h->rate = RATE; h->channels = 1; h->format = 5 /* float */;
    h->bufferSize = RATE / 25; h->targetGap = RATE * sizeof(float) / 25; h->pad = 0;
  }
  void stop() { if (h) h->written = 0; pos = 0; }
  void write(const float* data, int count, int stride) {
    float* ring = reinterpret_cast<float*>(h + 1);
    const int64_t before = h->written;
    if (before == 0) pos = 0;
    for (int i = 0; i < count; i++) {
      ring[pos] = data[i * stride];
      if (++pos == RING) pos = 0;
    }
    std::atomic_thread_fence(std::memory_order_seq_cst);
    h->written = before + int64_t(count) * int64_t(sizeof(float));
  }
};

// What the subwoofer plays: both sides together, only the low notes (24 dB per octave).
class Subwoofer {
  struct Stage { double x1 = 0, x2 = 0, y1 = 0, y2 = 0; } stages[2];
  double b0, a1, a2;
public:
  explicit Subwoofer(double frequency = 90) {
    const double w = 6.283185307 * frequency / RATE, alpha = std::sin(w) / std::sqrt(2.0), a0 = 1 + alpha;
    b0 = (1 - std::cos(w)) / 2 / a0; a1 = -2 * std::cos(w) / a0; a2 = (1 - alpha) / a0;
  }
  void process(const float* stereo, float* out, int frames) {
    for (int i = 0; i < frames; i++) {
      double v = (stereo[i * 2] + stereo[i * 2 + 1]) * 0.5;
      for (Stage& s : stages) {
        const double y = b0 * (v + 2 * s.x1 + s.x2) - a1 * s.y1 - a2 * s.y2;
        s.x2 = s.x1; s.x1 = v; s.y2 = s.y1; s.y1 = y; v = y;
      }
      out[i] = float(std::fmax(-1.0, std::fmin(1.0, v)));
    }
  }
};

// The player's own volume is turned down to QUIET so that the music isn't heard twice. Depending on the Windows
// version the capture may be taken before or after that volume, so this finds out which from the level it gets.
constexpr float QUIET = 0.001f;

class Level {
public:
  enum Mode { Unknown, Before, After };
  Mode mode = Unknown;
  float peak = 0;                           // of the last block, as sent to the game
  float loudest = 0;                        // as captured, for the log

  void settle(float seconds) { wait = seconds; }

  // Interleaved stereo in place. Leaves silence until it is sure of the level.
  void process(float* data, int frames) {
    const float dt = float(frames) / RATE;
    float raw = 0;
    for (int i = 0; i < frames * 2; i++) {
      if (!std::isfinite(data[i])) data[i] = 0;
      raw = std::fmax(raw, std::fabs(data[i]));
    }
    loudest = std::fmax(loudest, raw);
    if (wait > 0) { wait -= dt; return silence(data, frames); }
    if (raw > QUIET * 2) { mode = Before; low = 0; }
    else if (raw > QUIET * 0.001f && mode != After) {
      low += dt;
      if (low > (mode == Unknown ? 1.f : 5.f)) { mode = After; low = 0; }
    }
    if (mode == Unknown) return silence(data, frames);
    const float gain = mode == After ? 1 / QUIET : 1;
    peak = 0;
    for (int i = 0; i < frames * 2; i++) {
      data[i] = std::fmax(-1.f, std::fmin(1.f, data[i] * gain));
      peak = std::fmax(peak, std::fabs(data[i]));
    }
  }
private:
  float wait = 0, low = 0;
  void silence(float* data, int frames) { std::memset(data, 0, sizeof(float) * 2 * frames); peak = 0; }
};

// Shared with speakers.lua: keep both in the same order.
struct Control {
  volatile uint32_t gameBeat;               // the app adds 1 every frame
  volatile uint32_t enabled;
  volatile uint32_t testSpeaker;            // 0: music, 1 to 5: beeps from that speaker only
  volatile uint32_t helperBeat;
  volatile uint32_t state;
  volatile uint32_t error;
  volatile uint32_t levelMode;
  volatile float peak;
  volatile uint32_t pauseOnQuit;            // pause the music when the game closes
  volatile uint32_t closing;                // the app is being unloaded, most likely with the game
  char source[128];                         // from the app: who Windows says is playing
  char player[64];                          // from the helper: program being captured
};
static_assert(sizeof(Control) == 232);
enum State : uint32_t { Idle = 0, NoPlayer = 1, Silent = 2, Playing = 3, Testing = 4, Failed = 5 };
