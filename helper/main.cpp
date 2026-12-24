// ZC Stereo helper. Captures the sound of the music player only, turns the player itself down, and hands the
// sound to the game through shared memory. Puts the player's volume back when the game stops answering or closes.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <tlhelp32.h>
#include <avrt.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "audio.h"

// Log --------------------------------------------------------------------------------------------
static FILE* logFile;
static void say(const char* format, ...) {
  if (!logFile) return;
  SYSTEMTIME t; GetLocalTime(&t);
  fprintf(logFile, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
  va_list args; va_start(args, format); vfprintf(logFile, format, args); va_end(args);
  fputc('\n', logFile); fflush(logFile);
}

template <class T> struct Com {
  T* p = nullptr;
  Com() = default;
  Com(const Com&) = delete;
  Com& operator=(const Com&) = delete;
  ~Com() { reset(); }
  void reset() { if (p) { p->Release(); p = nullptr; } }
  T** out() { reset(); return &p; }
  void** outv() { return reinterpret_cast<void**>(out()); }
  T* operator->() const { return p; }
};

#include "pause.h"

static void* sharedMemory(const wchar_t* name, DWORD bytes) {
  HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, bytes, name);
  void* view = map ? MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, bytes) : nullptr;
  if (!view) say("shared memory %ls failed: %lu", name, GetLastError());
  return view;  // stays open until the program ends
}

// Which program plays the music --------------------------------------------------------------------
static std::string lower(std::string s) {
  for (char& c : s) c = char(tolower((unsigned char)c));
  return s;
}

static std::map<DWORD, std::string> programs() {
  std::map<DWORD, std::string> list;
  HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snapshot == INVALID_HANDLE_VALUE) return list;
  PROCESSENTRY32W e{}; e.dwSize = sizeof e;
  for (BOOL ok = Process32FirstW(snapshot, &e); ok; ok = Process32NextW(snapshot, &e)) {
    char name[MAX_PATH * 3] = "";
    WideCharToMultiByte(CP_UTF8, 0, e.szExeFile, -1, name, sizeof name, nullptr, nullptr);
    std::string s = lower(name);
    if (s.size() > 4 && s.compare(s.size() - 4, 4, ".exe") == 0) s.resize(s.size() - 4);
    list[e.th32ProcessID] = s;
  }
  CloseHandle(snapshot);
  return list;
}

static int suitability(const std::string& program, const std::string& source) {
  if (program.empty() || program == "acs") return 0;
  if (source.find(program) != std::string::npos) return 3;
  // Apple Music may play through its library process
  if (program == "amplibraryagent" && source.find("apple") != std::string::npos) return 2;
  for (const char* known : {"applemusic", "amplibraryagent", "itunes", "spotify", "tidal", "deezer", "amazon music",
      "foobar2000", "musicbee", "aimp", "winamp", "cider"})
    if (program == known) return 1;
  return 0;
}

struct Session { std::wstring id; DWORD pid; bool active; float volume; BOOL muted; ISimpleAudioVolume* control; };

class Sessions {
  Com<IMMDeviceEnumerator> devices;
public:
  std::vector<Session> list;
  ~Sessions() { clear(); }
  void clear() { for (auto& s : list) s.control->Release(); list.clear(); }
  HRESULT scan() {
    clear();
    HRESULT hr = S_OK;
    if (!devices.p) hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), devices.outv());
    if (FAILED(hr)) return hr;
    Com<IMMDeviceCollection> outputs;
    if (FAILED(hr = devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, outputs.out()))) return hr;
    UINT count = 0; outputs->GetCount(&count);
    for (UINT i = 0; i < count; i++) {
      Com<IMMDevice> device; Com<IAudioSessionManager2> manager; Com<IAudioSessionEnumerator> sessions;
      if (FAILED(outputs->Item(i, device.out()))) continue;
      if (FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, manager.outv()))) continue;
      if (FAILED(manager->GetSessionEnumerator(sessions.out()))) continue;
      int n = 0; sessions->GetCount(&n);
      for (int j = 0; j < n; j++) {
        Com<IAudioSessionControl> control; Com<IAudioSessionControl2> control2;
        if (FAILED(sessions->GetSession(j, control.out()))) continue;
        if (FAILED(control->QueryInterface(__uuidof(IAudioSessionControl2), control2.outv()))) continue;
        Session s{};
        if (FAILED(control2->GetProcessId(&s.pid)) || s.pid == 0) continue;
        AudioSessionState state{}; control->GetState(&state);
        if (state == AudioSessionStateExpired) continue;
        s.active = state == AudioSessionStateActive;
        if (FAILED(control->QueryInterface(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(&s.control)))) continue;
        s.control->GetMasterVolume(&s.volume);
        s.control->GetMute(&s.muted);
        LPWSTR id = nullptr;  // differs per output, as the player can have its own volume on each
        if (SUCCEEDED(control2->GetSessionInstanceIdentifier(&id)) && id) { s.id = id; CoTaskMemFree(id); }
        list.push_back(s);
      }
    }
    return S_OK;
  }
};

// Capture of one program (Windows calls it process loopback) -----------------------------------------
struct LoopbackParams { int type; DWORD pid; int mode; };  // AUDIOCLIENT_ACTIVATION_PARAMS, missing from older SDKs

class Activation final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject {
  LONG refs = 1;
public:
  HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  virtual ~Activation() { CloseHandle(done); }
  STDMETHODIMP QueryInterface(REFIID id, void** out) override {
    if (id == __uuidof(IUnknown) || id == __uuidof(IActivateAudioInterfaceCompletionHandler))
      *out = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
    else if (id == __uuidof(IAgileObject)) *out = static_cast<IAgileObject*>(this);
    else { *out = nullptr; return E_NOINTERFACE; }
    AddRef(); return S_OK;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
  STDMETHODIMP_(ULONG) Release() override { LONG n = InterlockedDecrement(&refs); if (!n) delete this; return n; }
  STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) override { SetEvent(done); return S_OK; }
};

class Capture {
  Com<IAudioClient> client; Com<IAudioCaptureClient> reader;
public:
  HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bool running() const { return reader.p != nullptr; }
  void stop() { if (client.p) client->Stop(); reader.reset(); client.reset(); }

  HRESULT start(DWORD pid) {
    stop();
    using Activate = HRESULT(WINAPI*)(LPCWSTR, REFIID, PROPVARIANT*, IActivateAudioInterfaceCompletionHandler*, IActivateAudioInterfaceAsyncOperation**);
    static auto activate = reinterpret_cast<Activate>(reinterpret_cast<void*>(GetProcAddress(LoadLibraryW(L"mmdevapi.dll"), "ActivateAudioInterfaceAsync")));
    if (!activate) return E_NOTIMPL;
    LoopbackParams params{1 /* process loopback */, pid, 0 /* this program and its children */};
    PROPVARIANT value{}; value.vt = VT_BLOB; value.blob.cbSize = sizeof params; value.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
    Com<Activation> handler; handler.p = new Activation;
    Com<IActivateAudioInterfaceAsyncOperation> operation;
    HRESULT hr = activate(L"VAD\\Process_Loopback", __uuidof(IAudioClient), &value, handler.p, operation.out());
    if (FAILED(hr)) return hr;
    if (WaitForSingleObject(handler->done, 3000) != WAIT_OBJECT_0) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    HRESULT result = E_FAIL; Com<IUnknown> unknown;
    if (FAILED(hr = operation->GetActivateResult(&result, unknown.out()))) return hr;
    if (FAILED(result)) return result;
    if (FAILED(hr = unknown->QueryInterface(__uuidof(IAudioClient), client.outv()))) return hr;
    WAVEFORMATEX f{}; f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT; f.nChannels = 2; f.nSamplesPerSec = RATE;
    f.wBitsPerSample = 32; f.nBlockAlign = 8; f.nAvgBytesPerSec = RATE * 8;
    if (SUCCEEDED(hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 2000000, 0, &f, nullptr)))
      if (SUCCEEDED(hr = client->SetEventHandle(ready)))
        if (SUCCEEDED(hr = client->GetService(__uuidof(IAudioCaptureClient), reader.outv())))
          hr = client->Start();
    if (FAILED(hr)) stop();
    return hr;
  }

  // Calls use(samples, frames) for everything that has arrived.
  template <class F> HRESULT read(std::vector<float>& buffer, F use) {
    UINT32 size = 0; HRESULT hr;
    while (SUCCEEDED(hr = reader->GetNextPacketSize(&size)) && size) {
      BYTE* data; UINT32 frames; DWORD flags;
      if (FAILED(hr = reader->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) return hr;
      if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
      buffer.assign(frames * 2, 0.f);
      if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) memcpy(buffer.data(), data, frames * 8);
      reader->ReleaseBuffer(frames);
      use(buffer.data(), int(frames));
    }
    return hr;
  }
};

// -------------------------------------------------------------------------------------------------
static double seconds() {
  static const ULONGLONG start = GetTickCount64();
  return double(GetTickCount64() - start) / 1000;
}

// Two threads: one looks for the player and sets its volume, which can take a while, the other only moves sound.
class Helper {
  Control* control; Sessions sessions;
  DWORD player = 0;
  struct Setting { float volume; BOOL muted; };
  std::map<std::wstring, Setting> original;  // what the player was set to on each output
  std::string lastList, heard;      // heard: the program captured last
  HANDLE game = nullptr;
  double nextScan = 0, nextTry = 0, nextReport = 0;

  std::mutex lock;                  // for everything below
  Stream streams[SPEAKERS]; Capture capture; Level level; Subwoofer subwoofer;
  std::vector<float> buffer, low;
  HRESULT ended = S_OK;
  double lastSound = -10, lastPacket = 0;
  ULONGLONG beepStart = 0; int64_t beepSamples = 0;
  bool closing = false;

  // Finding the player ---------------------------------------------------------------------------
  // Turned down but never muted: Windows gives silence for a muted program.
  void quieten() {
    for (auto& s : sessions.list) if (s.pid == player) {
      const bool turnedDown = std::fabs(s.volume - QUIET) <= QUIET * 0.05f;
      // already turned down when first seen means that an earlier run was cut short
      original.emplace(s.id, Setting{turnedDown ? 1 : s.volume, s.muted});
      if (turnedDown && !s.muted) continue;
      { std::lock_guard<std::mutex> hold(lock); level.settle(0.4f); }
      HRESULT hr = s.control->SetMasterVolume(QUIET, nullptr);
      if (SUCCEEDED(hr) && s.muted) hr = s.control->SetMute(FALSE, nullptr);
      say("player volume %.4f%s -> %.4f (%08lx)", s.volume, s.muted ? " muted" : "", QUIET, (unsigned long)hr);
    }
  }

  void restore() {
    if (original.empty()) return;
    sessions.scan();
    for (auto& s : sessions.list) if (auto o = original.find(s.id); o != original.end()) {
      if (o->second.muted) s.control->SetMute(TRUE, nullptr);
      s.control->SetMasterVolume(o->second.volume, nullptr);
      say("player volume back to %.4f%s", o->second.volume, o->second.muted ? " muted" : "");
    }
    original.clear();
  }

  void release() {
    {
      std::lock_guard<std::mutex> hold(lock);
      capture.stop(); ended = S_OK;
      for (auto& s : streams) s.stop();
    }
    restore();
    player = 0; control->peak = 0; control->player[0] = 0;
  }

  void findGame() {
    for (auto& [pid, name] : programs()) if (name == "acs" && !game) game = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!game) say("the game was not found, so the music can't be paused when it closes");
  }

  // Done while the player is still turned down, so that nothing is heard after the game.
  void pauseMusic() {
    int paused = 0;
    HRESULT hr = media::pause([this](const std::string& app) { return !heard.empty() && suitability(heard, lower(app)) >= 2; }, paused);
    say("the game has closed, players paused: %d (%08lx)", paused, (unsigned long)hr);
    if (paused) Sleep(400);  // some fade out
  }

  void scan() {
    HRESULT hr;
    { std::lock_guard<std::mutex> hold(lock); hr = ended; }
    if (FAILED(hr)) { say("capture ended: %08lx", (unsigned long)hr); release(); }
    if (FAILED(hr = sessions.scan())) { control->error = hr; control->state = Failed; return; }
    auto names = programs();
    char source[sizeof control->source]; memcpy(source, control->source, sizeof source); source[sizeof source - 1] = 0;
    std::string from = lower(source), list;
    DWORD best = 0; int bestScore = 0;
    for (auto& s : sessions.list) {
      const std::string& name = names[s.pid];
      list += " " + name + (s.active ? "*" : "");
      int score = suitability(name, from);
      if (score) score = score * 2 + (s.active ? 5 : 0) + (s.pid == player ? 1 : 0);
      if (score > bestScore) { best = s.pid; bestScore = score; }
    }
    if (list != lastList) { say("programs with sound (* playing):%s | Windows says: %s", list.c_str(), from.c_str()); lastList = list; }
    if (best != player) {
      release();
      sessions.scan();
      player = best; nextTry = 0;
      strncpy(control->player, best ? names[best].c_str() : "", sizeof control->player - 1);
      if (best) heard = names[best];
      say("player: %s (%lu)", control->player, best);
    }
    if (!player) { control->state = NoPlayer; return; }
    bool running;
    {
      std::lock_guard<std::mutex> hold(lock);
      if (!capture.running() && seconds() >= nextTry) {
        level = Level();
        hr = capture.start(player);
        control->error = FAILED(hr) ? hr : 0;
        say("capture: %08lx", (unsigned long)hr);
        if (FAILED(hr)) { control->state = Failed; nextTry = seconds() + 5; }
      }
      running = capture.running();
    }
    if (running && seconds() >= nextReport) {
      nextReport = seconds() + 10;
      std::lock_guard<std::mutex> hold(lock);
      say("captured peak %.7f, sent %.3f, mode %d", level.loudest, control->peak, level.mode);
      level.loudest = 0;
    }
    if (running) quieten();  // never without a working capture, or the music would just stop
  }

  // Sound ----------------------------------------------------------------------------------------
  void music() {
    HRESULT hr = capture.read(buffer, [&](float* data, int frames) {
      const auto before = level.mode;
      level.process(data, frames);
      if (level.mode != before) say("capture is taken %s the player's volume", level.mode == Level::Before ? "before" : "after");
      const double now = seconds();
      if (now - lastPacket > 0.3) for (auto& s : streams) s.stop();  // a gap: start the stream afresh
      lastPacket = now;
      if (level.peak > 0.0005f) lastSound = now;
      control->peak = std::fmax(level.peak, control->peak * 0.9f);
      low.resize(frames);
      subwoofer.process(data, low.data(), frames);
      for (int i = 0; i < SPEAKERS - 1; i++) streams[i].write(data + i % 2, frames, 2);
      streams[SPEAKERS - 1].write(low.data(), frames, 1);
    });
    control->levelMode = level.mode;
    if (FAILED(hr)) { ended = hr; capture.stop(); return; }
    if (seconds() - lastPacket > 0.3) control->peak = 0;
    control->state = seconds() - lastSound < 1 ? Playing : Silent;
  }

  // Short beeps from one speaker, to check the game's side without any music.
  void beeps(uint32_t speaker) {
    const ULONGLONG now = GetTickCount64();
    if (!beepStart) { beepStart = now; beepSamples = 0; for (auto& s : streams) s.stop(); }
    const bool deep = speaker == SPEAKERS;  // a low note for the subwoofer
    const int64_t due = int64_t(now - beepStart) * RATE / 1000 + RATE / 50 - beepSamples;
    if (due <= 0) return;
    const int frames = int(std::min<int64_t>(due, RATE / 5));
    buffer.assign(frames * 2, 0.f);  // beeps, then silence for the other speakers
    for (int i = 0; i < frames; i++, beepSamples++) {
      const double t = double(beepSamples) / RATE, beat = fmod(t, 0.6);
      if (beat < 0.25) buffer[i] = float((deep ? 0.5 : 0.2) * sin(6.283185307 * (deep ? 55 : 660) * t) * std::min(1.0, std::min(beat, 0.25 - beat) * 100));
    }
    for (uint32_t i = 0; i < SPEAKERS; i++) streams[i].write(buffer.data() + (i + 1 == speaker ? 0 : frames), frames, 1);
    control->state = Testing; control->peak = 0.2f;
  }

  uint32_t testing() const { const uint32_t n = control->testSpeaker; return n <= SPEAKERS ? n : 0; }

public:
  Helper(Control* c, void** memory) : control(c) { for (int i = 0; i < SPEAKERS; i++) streams[i].open(memory[i]); }

  void sound() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    DWORD task = 0; AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
    for (;;) {
      WaitForSingleObject(capture.ready, 10);
      std::lock_guard<std::mutex> hold(lock);
      if (closing) return;
      if (capture.running()) music();
      else if (control->enabled && testing()) beeps(testing());
      else if (beepStart) { beepStart = 0; control->peak = 0; for (auto& s : streams) s.stop(); }
    }
  }

  void run() {
    findGame();
    std::thread mover([this] { sound(); });
    uint32_t beat = control->gameBeat; double beatTime = seconds(); bool on = false;
    for (;; Sleep(20)) {
      control->helperBeat = control->helperBeat + 1;
      const double now = seconds();
      if (control->gameBeat != beat) { beat = control->gameBeat; beatTime = now; }
      if (game && WaitForSingleObject(game, 0) == WAIT_OBJECT_0) {
        if (control->pauseOnQuit) pauseMusic();
        else say("the game has closed");
        break;
      }
      if (now - beatTime > 30) { say("the game is gone, closing"); break; }
      const bool want = control->enabled && now - beatTime < (control->closing ? 20 : 5);
      if (want != on) { say(want ? "on" : "off"); on = want; nextScan = 0; if (!on) release(); }
      if (!on) { control->state = Idle; continue; }
      if (testing()) { if (player) release(); nextScan = 0; continue; }
      if (now >= nextScan) { nextScan = now + 0.5; scan(); }
    }
    release();
    { std::lock_guard<std::mutex> hold(lock); closing = true; }
    mover.join();
    control->state = Idle;
  }
};

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  CreateMutexW(nullptr, TRUE, L"Local\\ZCStereo.Helper");
  if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
  wchar_t path[MAX_PATH]; GetTempPathW(MAX_PATH, path); wcscat(path, L"ZCStereo.log");
  logFile = _wfopen(path, L"w");
  say("ZC Stereo helper 1.2");
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  auto* control = static_cast<Control*>(sharedMemory(L"ZCStereo.Control", sizeof(Control)));
  void* memory[SPEAKERS];
  for (int i = 0; i < SPEAKERS; i++) {
    wchar_t name[64]; swprintf(name, 64, L"ZCStereo.%d", i + 1);
    if (!(memory[i] = sharedMemory(name, STREAM_BYTES))) return 1;
  }
  if (!control) return 1;
  Helper(control, memory).run();
  return 0;
}
