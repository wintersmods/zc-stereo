// Plays the game's part against the real ZCStereo.exe. Build like the helper, run on Windows or Wine:
//   test_helper.exe <path to ZCStereo.exe>
// Renamed to acs.exe and with a second argument it only starts the helper and quits, as the game does.
#include <windows.h>
#include <cstdio>
#include "../helper/audio.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static void* map(const char* name, DWORD n) { return MapViewOfFile(CreateFileMappingA(INVALID_HANDLE_VALUE, 0, PAGE_READWRITE, 0, n, name), FILE_MAP_ALL_ACCESS, 0, 0, n); }
static Control* c; static StreamHeader* s[SPEAKERS];
static void play(int ms) { for (int t = 0; t < ms; t += 10) { c->gameBeat = c->gameBeat + 1; Sleep(10); } }
static float loud(int i) { float m = 0; auto* r = (float*)(s[i] + 1); for (int k = 0; k < RING; k++) m = fmaxf(m, fabsf(r[k])); return m; }
int main(int, char** v) {
  c = (Control*)map("ZCStereo.Control", sizeof(Control));
  for (int i = 0; i < SPEAKERS; i++) { char n[40]; sprintf(n, "ZCStereo.%d", i + 1); s[i] = (StreamHeader*)map(n, STREAM_BYTES); }
  STARTUPINFOA si{sizeof si}; PROCESS_INFORMATION p{}, q{};
  CHECK(CreateProcessA(v[1], 0, 0, 0, 0, 0, 0, 0, &si, &p));
  if (v[2]) { c->pauseOnQuit = c->enabled = 1; play(1500); CHECK(c->state != Idle); c->closing = 1; return 0; }
  play(1500); CHECK(c->helperBeat > 10); CHECK(c->state == Idle); CHECK(s[3]->rate == 48000 && s[3]->channels == 1 && s[3]->format == 5);
  CHECK(CreateProcessA(v[1], 0, 0, 0, 0, 0, 0, 0, &si, &q)); CHECK(WaitForSingleObject(q.hProcess, 3000) == WAIT_OBJECT_0);  // only one runs
  strcpy(c->source, "Spotify.exe"); c->enabled = 1; c->testSpeaker = 2; play(500);
  CHECK(c->state == Testing); long long a = s[1]->written; ULONGLONG t = GetTickCount64(); play(2000);
  double rate = double(s[1]->written - a) / 4 / (GetTickCount64() - t) * 1000; printf("samples per second: %.0f\n", rate); CHECK(rate > 47000 && rate < 49000);
  CHECK(loud(1) > 0.15f && loud(1) < 0.21f && loud(0) == 0 && loud(2) == 0 && loud(3) == 0);
  c->testSpeaker = 5; play(1500); CHECK(loud(4) > 0.4f && loud(4) < 0.51f);
  c->testSpeaker = 0; play(1500); printf("music state %u error %08x\n", c->state, c->error); CHECK(c->state == NoPlayer || c->state == Failed); CHECK(s[1]->written == 0);
  c->enabled = 0; play(300); CHECK(c->state == Idle);
  c->enabled = 1; play(700); CHECK(c->state != Idle); Sleep(5600); CHECK(c->state == Idle);  // game hangs: lets go of the player
  play(700); CHECK(c->state != Idle);                                                        // and comes back
  CHECK(WaitForSingleObject(p.hProcess, 34000) == WAIT_OBJECT_0);                            // game gone: closes itself
  puts("helper checks passed");
}
