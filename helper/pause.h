// Pauses the music through the Windows media controls. Unlike a media key this never starts music that is not playing.
#pragma once
#include <windows.h>
#include <asyncinfo.h>
#include <inspectable.h>
#include <roapi.h>
#include <winstring.h>
#include <string>

// Windows.Media.Control, which the MinGW headers don't have. Only the first functions of each interface, in order.
namespace media {
struct Info : IInspectable { virtual HRESULT WINAPI Controls(void**) = 0; virtual HRESULT WINAPI Status(int*) = 0; };
struct Session : IInspectable {
  virtual HRESULT WINAPI App(HSTRING*) = 0;
  virtual HRESULT WINAPI PropertiesAsync(void**) = 0;
  virtual HRESULT WINAPI Timeline(void**) = 0;
  virtual HRESULT WINAPI PlaybackInfo(Info**) = 0;
  virtual HRESULT WINAPI PlayAsync(IInspectable**) = 0;
  virtual HRESULT WINAPI PauseAsync(IInspectable**) = 0;
};
struct Sessions : IInspectable {  // IVectorView
  virtual HRESULT WINAPI GetAt(UINT32, Session**) = 0;
  virtual HRESULT WINAPI Size(UINT32*) = 0;
};
struct Manager : IInspectable {
  virtual HRESULT WINAPI Current(Session**) = 0;
  virtual HRESULT WINAPI All(Sessions**) = 0;
};
struct Request : IInspectable {   // IAsyncOperation
  virtual HRESULT WINAPI SetCompleted(void*) = 0;
  virtual HRESULT WINAPI GetCompleted(void**) = 0;
  virtual HRESULT WINAPI Results(Manager**) = 0;
};
struct Statics : IInspectable { virtual HRESULT WINAPI RequestAsync(Request**) = 0; };
constexpr GUID StaticsId = {0x2050c4ee, 0x11a0, 0x57de, {0xae, 0xd7, 0xc9, 0x7c, 0x70, 0x33, 0x82, 0x45}};
constexpr GUID AsyncInfoId = {0x00000036, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
constexpr int StatusPlaying = 4;

inline HRESULT finished(IInspectable* operation) {
  Com<IAsyncInfo> info; AsyncStatus status = AsyncStatus::Started;
  HRESULT hr = operation->QueryInterface(AsyncInfoId, info.outv());
  for (int i = 0; SUCCEEDED(hr) && i < 100; i++, Sleep(10)) {
    if (FAILED(hr = info->get_Status(&status))) break;
    if (status != AsyncStatus::Started) return status == AsyncStatus::Completed ? S_OK : E_FAIL;
  }
  return FAILED(hr) ? hr : HRESULT_FROM_WIN32(ERROR_TIMEOUT);
}

inline std::string appName(Session* session) {
  HSTRING id = nullptr; char text[256] = "";
  if (SUCCEEDED(session->App(&id))) {
    WideCharToMultiByte(CP_UTF8, 0, WindowsGetStringRawBuffer(id, nullptr), -1, text, sizeof text - 1, nullptr, nullptr);
    WindowsDeleteString(id);
  }
  return text;
}

// Pauses what the media controls show, and every other player for which isOurs(app) is true. Returns how many it paused.
template <class F> HRESULT pause(F isOurs, int& paused) {
  paused = 0;
  const wchar_t* name = L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager";
  HSTRING_HEADER header; HSTRING text = nullptr;
  Com<Statics> statics; Com<Request> request; Com<Manager> manager; Com<Session> current; Com<Sessions> all;
  HRESULT hr = WindowsCreateStringReference(name, UINT32(wcslen(name)), &header, &text);
  if (FAILED(hr) || FAILED(hr = RoGetActivationFactory(text, StaticsId, statics.outv()))) return hr;
  if (FAILED(hr = statics->RequestAsync(request.out())) || FAILED(hr = finished(request.p))) return hr;
  if (FAILED(hr = request->Results(manager.out()))) return hr;
  if (!manager.p) return E_POINTER;
  std::string shown;
  if (SUCCEEDED(manager->Current(current.out())) && current.p) shown = appName(current.p);
  UINT32 count = 0;
  if (FAILED(hr = manager->All(all.out())) || FAILED(hr = all->Size(&count))) return hr;
  for (UINT32 i = 0; i < count; i++) {
    Com<Session> session; Com<Info> info; Com<IInspectable> operation; int status = 0;
    if (FAILED(all->GetAt(i, session.out())) || !session.p) continue;
    const std::string app = appName(session.p);
    if (app != shown && !isOurs(app)) continue;
    if (FAILED(session->PlaybackInfo(info.out())) || !info.p || FAILED(info->Status(&status)) || status != StatusPlaying) continue;
    if (SUCCEEDED(hr = session->PauseAsync(operation.out())) && SUCCEEDED(hr = finished(operation.p))) paused++;
  }
  return hr;
}
}
