#include <System/EventPump.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <limits>
#include <vector>

// 掴んでいる間も動くための2つのファイバー
// ループ側: 利用者のコード / 取り込み側: SDL_PumpEvents()
namespace Teller::Internal {
namespace {
constexpr UINT alarmMessage = WM_APP;
constexpr const wchar_t *alarmClassName = L"TellerEventPump";

constexpr Uint64 detectionNs = 5 * SDL_NS_PER_MS; // 掴んだことの検出までの時間
constexpr Uint64 minimumFeedNs = 1 * SDL_NS_PER_MS; // 1周期に渡す時間の下限
constexpr Uint64 noDeadline = (std::numeric_limits<Uint64>::max)();

constexpr Uint64 cancelStepNs = 10 * SDL_NS_PER_MS;
constexpr int maxCancelSteps = 100;

// 定数初期化のみ(初期化順と破棄順の対策)
struct PumpState {
  bool prepared = false;
  bool failed = false; // 再試行なし

  LPVOID loopFiber = nullptr;
  LPVOID pumpFiber = nullptr;
  HWND alarmWindow = nullptr;
  HANDLE alarmTimer = nullptr;

  bool runsWhileHeld = false;
  bool suspended = false;    // SDL_PumpEvents()の途中
  bool detecting = false;    // 掴んでいない状態からの取り込み中
  bool frameClicked = false; // 今の取り込みでの枠とタイトルバーの押下
  Uint64 deadlineNs = 0;
  Uint64 fedNs = 0; // 今の周期に渡した時間
};
PumpState pump;

// SDL3に伝えた押下中のキー
struct PressedKey {
  HWND hwnd = nullptr;
  WPARAM virtualKey = 0;
  LPARAM position = 0;                          // lParamの物理位置
  Uint16 raw = 0;                               // SDL_KeyboardEvent::raw
  SDL_Scancode scancode = SDL_SCANCODE_UNKNOWN; // 通知の受け取り後に確定
  bool releasedEarly = false;                   // OSの通知より先に解放
  DWORD releasedTick = 0;
};

std::vector<PressedKey> &pressedKeys() {
  // 破棄順対策
  static auto *instance = new std::vector<PressedKey>;
  return *instance;
}

// GetLastError()の変更前に限る
void logError(const char *what) {
  SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Teller::LoopCtrl: %s failed: %lu",
               what, GetLastError());
}

HWND handleOf(SDL_Window *window) {
  return static_cast<HWND>(
      SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                             SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
}

// SDL3のウインドウ以外はnullptr
SDL_Window *findWindow(HWND hwnd) {
  if (hwnd == nullptr) {
    return nullptr;
  }
  SDL_Window *found = nullptr;
  SDL_Window **windows = SDL_GetWindows(nullptr);
  for (int index = 0; windows != nullptr && windows[index] != nullptr;
       ++index) {
    if (handleOf(windows[index]) == hwnd) {
      found = windows[index];
      break;
    }
  }
  SDL_free(windows);
  return found;
}

GUITHREADINFO readThreadInfo() {
  GUITHREADINFO info{};
  info.cbSize = sizeof(info);
  GetGUIThreadInfo(GetCurrentThreadId(), &info);
  return info;
}

constexpr DWORD menuFlags =
    GUI_INMENUMODE | GUI_SYSTEMMENUMODE | GUI_POPUPMENUMODE;

bool isDown(int virtualKey) {
  return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

bool looksHeld() {
  for (const int button :
       {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2}) {
    if (isDown(button)) {
      return true;
    }
  }
  const GUITHREADINFO info = readThreadInfo();
  return (info.flags & (GUI_INMOVESIZE | menuFlags)) != 0 ||
         info.hwndCapture != nullptr;
}

void setAlarm(Uint64 targetNs) {
  const Uint64 now = SDL_GetTicksNS();
  const Uint64 waitNs = targetNs > now ? targetNs - now : 0;
  LARGE_INTEGER due;
  due.QuadPart = -static_cast<LONGLONG>(waitNs / 100); // 負は相対時間
  if (!SetWaitableTimer(pump.alarmTimer, &due, 0, nullptr, nullptr, FALSE)) {
    logError("SetWaitableTimer");
  }
}

DWORD WINAPI runAlarm(void *) {
  while (WaitForSingleObject(pump.alarmTimer, INFINITE) == WAIT_OBJECT_0) {
    // ボタンの押下中はPostMessageW()の通知が不達
    SendNotifyMessageW(pump.alarmWindow, alarmMessage, 0, 0);
  }
  return 0;
}

LRESULT CALLBACK handleAlarm(HWND hwnd, UINT message, WPARAM wParam,
                             LPARAM lParam) {
  if (message != alarmMessage) {
    return DefWindowProcW(hwnd, message, wParam, lParam);
  }
  // 遅れて届いた通知の除外
  if (GetCurrentFiber() != pump.pumpFiber || pump.deadlineNs == noDeadline) {
    return 0;
  }
  const Uint64 now = SDL_GetTicksNS();
  if (now < pump.deadlineNs) {
    setAlarm(pump.deadlineNs);
    return 0;
  }
  if (pump.detecting && !looksHeld()) {
    pump.deadlineNs = now + detectionNs;
    setAlarm(pump.deadlineNs);
    return 0;
  }
  SwitchToFiber(pump.loopFiber);
  return 0;
}

void CALLBACK runPump(void *) {
  for (;;) {
    SDL_PumpEvents();
    pump.suspended = false;
    pump.frameClicked = false;
    SwitchToFiber(pump.loopFiber);
  }
}

// SDL_PumpEvents()の終了か時刻まで
void resumePump(Uint64 deadlineNs) {
  pump.detecting = !pump.suspended;
  pump.suspended = true;
  pump.deadlineNs = deadlineNs;
  pump.loopFiber = GetCurrentFiber();
  if (deadlineNs != noDeadline) {
    setAlarm(deadlineNs);
  }
  SwitchToFiber(pump.pumpFiber);
  CancelWaitableTimer(pump.alarmTimer);
}

enum class Hold {
  none,
  mouse,  // マウスによる移動と大きさの変更
  system, // キーボードによる移動と大きさの変更とメニュー
};

// 取り込み中の通知の時点の状態
Hold currentHold() {
  if (!pump.runsWhileHeld || GetCurrentFiber() != pump.pumpFiber) {
    return Hold::none;
  }
  const DWORD flags = readThreadInfo().flags;
  if ((flags & menuFlags) != 0) {
    return Hold::system;
  }
  if ((flags & GUI_INMOVESIZE) == 0) {
    return Hold::none;
  }
  const bool buttonDown = (GetKeyState(VK_LBUTTON) & 0x8000) != 0 ||
                          (GetKeyState(VK_RBUTTON) & 0x8000) != 0;
  return buttonDown ? Hold::mouse : Hold::system;
}

constexpr LPARAM positionMask = 0x01FF0000; // スキャンコードと拡張キーのビット
constexpr LPARAM repeatBit = 0x40000000;

// SDL3のWindowsScanCodeToSDLScanCode()と同じ値
Uint16 rawOf(WPARAM virtualKey, LPARAM position) {
  const UINT scan = (static_cast<UINT>(position) >> 16) & 0x7F;
  const bool extended = (position & 0x01000000) != 0;
  constexpr Uint16 pauseRaw = 0xE046;
  if (scan == 0) {
    const UINT mapped = MapVirtualKeyW(static_cast<UINT>(virtualKey) & 0xFFFF,
                                       MAPVK_VK_TO_VSC_EX);
    return mapped == 0xE11D ? pauseRaw : static_cast<Uint16>(mapped);
  }
  if (extended) {
    return static_cast<Uint16>(0xE000 | scan);
  }
  return scan == 0x45 ? pauseRaw : static_cast<Uint16>(scan);
}

// NumLockがオンのときの仮想キー(テンキー以外は0)
int numpadKeyOf(Uint16 raw) {
  switch (raw) {
  case 0x47:
    return VK_NUMPAD7;
  case 0x48:
    return VK_NUMPAD8;
  case 0x49:
    return VK_NUMPAD9;
  case 0x4B:
    return VK_NUMPAD4;
  case 0x4C:
    return VK_NUMPAD5;
  case 0x4D:
    return VK_NUMPAD6;
  case 0x4F:
    return VK_NUMPAD1;
  case 0x50:
    return VK_NUMPAD2;
  case 0x51:
    return VK_NUMPAD3;
  case 0x52:
    return VK_NUMPAD0;
  case 0x53:
    return VK_DECIMAL;
  default:
    return 0;
  }
}

bool isPhysicallyDown(const PressedKey &key) {
  // 左右の区別あり
  const auto mapped =
      static_cast<int>(MapVirtualKeyW(key.raw, MAPVK_VSC_TO_VK_EX));
  if (const int numpadKey = numpadKeyOf(key.raw); numpadKey != 0) {
    return isDown(numpadKey) || isDown(mapped);
  }
  const bool ambiguous =
      key.virtualKey == VK_SHIFT || key.virtualKey == VK_CONTROL ||
      key.virtualKey == VK_MENU || key.virtualKey == VK_PROCESSKEY;
  return isDown(ambiguous && mapped != 0 ? mapped
                                         : static_cast<int>(key.virtualKey));
}

// SDL3のウインドウプロシージャへ直接送信
void sendKey(const PressedKey &key, bool down) {
  constexpr LPARAM releaseBits = 0xC0000000;
  SendMessageW(key.hwnd, down ? WM_KEYDOWN : WM_KEYUP, key.virtualKey,
               key.position | 1 | (down ? 0 : releaseBits));
}

std::vector<PressedKey>::iterator findKey(Uint16 raw) {
  return std::ranges::find(pressedKeys(), raw, &PressedKey::raw);
}

void rememberKey(const MSG &message, Uint16 raw) {
  std::vector<PressedKey> &keys = pressedKeys();
  auto key = findKey(raw);
  if (key == keys.end()) {
    key = keys.insert(key, PressedKey{});
  }
  key->hwnd = message.hwnd;
  key->virtualKey = message.wParam;
  key->position = message.lParam & positionMask;
  key->raw = raw;
  key->releasedEarly = false;
}

void handleKeyDown(MSG &message) {
  const Uint16 raw = rawOf(message.wParam, message.lParam);
  if (const auto key = findKey(raw);
      key != pressedKeys().end() && key->releasedEarly &&
      (message.lParam & repeatBit) != 0 &&
      static_cast<LONG>(message.time - key->releasedTick) <= 0) {
    message.message = WM_NULL; // 解放より前のキーリピート
    return;
  }

  switch (currentHold()) {
  case Hold::none: {
    rememberKey(message, raw);
    return;
  }
  case Hold::system: { // OSの操作
    return;
  }
  case Hold::mouse: {
    if (message.wParam == VK_ESCAPE) { // 掴む前の位置に戻す操作
      return;
    }
    // ウインドウを閉じる通知の防止
    const bool closes =
        message.wParam == VK_F4 && (SDL_GetModState() & SDL_KMOD_ALT) != 0;
    if (!closes) {
      rememberKey(message, raw);
      SendMessageW(message.hwnd, message.message, message.wParam,
                   message.lParam);
    }
    message.message = WM_NULL; // 矢印キーによる移動の防止
    return;
  }
  }
}

void handleKeyUp(MSG &message) {
  std::vector<PressedKey> &keys = pressedKeys();
  const auto key = findKey(rawOf(message.wParam, message.lParam));
  const bool remembered = key != keys.end();
  if (remembered) {
    keys.erase(key);
  }

  const Hold hold = currentHold();
  if (hold == Hold::none) {
    return;
  }
  const bool usedByOs = hold == Hold::system || message.wParam == VK_ESCAPE;
  if (remembered || !usedByOs) {
    SendMessageW(message.hwnd, message.message, message.wParam, message.lParam);
  }
  if (!usedByOs) {
    message.message = WM_NULL;
  }
}

LRESULT CALLBACK watchMessages(int code, WPARAM removal, LPARAM param) {
  if (code == HC_ACTION && removal == PM_REMOVE) {
    MSG &message = *reinterpret_cast<MSG *>(param);
    if (message.message >= WM_NCLBUTTONDOWN &&
        message.message <= WM_NCMBUTTONDBLCLK) {
      pump.frameClicked = true;
    }
    const bool down =
        message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN;
    const bool up =
        message.message == WM_KEYUP || message.message == WM_SYSKEYUP;
    if ((down || up) && findWindow(message.hwnd) != nullptr) {
      if (down) {
        handleKeyDown(message);
      } else {
        handleKeyUp(message);
      }
    }
  }
  return CallNextHookEx(nullptr, code, removal, param);
}

// 解放の通知の漏れ対策
void releaseMissedKeys() {
  for (PressedKey &key : pressedKeys()) {
    if (!key.releasedEarly && !isPhysicallyDown(key)) {
      key.releasedEarly = true;
      key.releasedTick = GetTickCount();
      sendKey(key, false);
    }
  }
}

// pauseへの変更時
void releaseAllKeys() {
  for (PressedKey &key : pressedKeys()) {
    sendKey(key, false);
  }
  pressedKeys().clear();
}

void rememberScancode(const SDL_KeyboardEvent &event) {
  if (event.raw == 0) {
    return;
  }
  if (const auto key = findKey(event.raw); key != pressedKeys().end()) {
    key->scancode = event.scancode;
  }
}

// SDL_ResetKeyboard()による解放ならtrue
bool undoReset(const SDL_KeyboardEvent &event) {
  if (event.raw != 0 || !pump.runsWhileHeld ||
      event.scancode == SDL_SCANCODE_UNKNOWN) {
    return false;
  }
  std::vector<PressedKey> &keys = pressedKeys();
  const auto key =
      std::ranges::find(keys, event.scancode, &PressedKey::scancode);
  if (key == keys.end() || key->releasedEarly || !isPhysicallyDown(*key)) {
    return false;
  }
  SDL_Window *window = SDL_GetWindowFromID(event.windowID);
  if (window == nullptr || window != SDL_GetKeyboardFocus()) {
    return false;
  }

  // CapsLockなどの反転の防止
  constexpr SDL_Keymod locks = SDL_KMOD_CAPS | SDL_KMOD_NUM | SDL_KMOD_SCROLL;
  const SDL_Keymod before = SDL_GetModState();
  sendKey(*key, true);
  SDL_SetModState(
      static_cast<SDL_Keymod>((SDL_GetModState() & ~locks) | (before & locks)));
  return true;
}

bool prepare() {
  if (pump.prepared || pump.failed) {
    return pump.prepared;
  }
  pump.failed = true; // 途中で戻る場合

  pump.alarmTimer = CreateWaitableTimerExW(
      nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
      TIMER_ALL_ACCESS);
  if (pump.alarmTimer == nullptr) {
    logError("CreateWaitableTimerExW");
    return false;
  }

  WNDCLASSW windowClass{};
  windowClass.lpfnWndProc = handleAlarm;
  windowClass.hInstance = GetModuleHandleW(nullptr);
  windowClass.lpszClassName = alarmClassName;
  if (RegisterClassW(&windowClass) == 0) {
    logError("RegisterClassW");
    return false;
  }
  pump.alarmWindow =
      CreateWindowExW(0, alarmClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                      nullptr, windowClass.hInstance, nullptr);
  if (pump.alarmWindow == nullptr) {
    logError("CreateWindowExW");
    return false;
  }

  if (!IsThreadAFiber() &&
      ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH) == nullptr) {
    logError("ConvertThreadToFiberEx");
    return false;
  }
  pump.pumpFiber =
      CreateFiberEx(0, 0, FIBER_FLAG_FLOAT_SWITCH, runPump, nullptr);
  if (pump.pumpFiber == nullptr) {
    logError("CreateFiberEx");
    return false;
  }

  const HANDLE thread = CreateThread(nullptr, 0, runAlarm, nullptr, 0, nullptr);
  if (thread == nullptr) {
    logError("CreateThread");
    return false;
  }
  CloseHandle(thread);

  if (SetWindowsHookExW(WH_GETMESSAGE, watchMessages, nullptr,
                        GetCurrentThreadId()) == nullptr) {
    logError("SetWindowsHookExW");
    return false;
  }

  pump.failed = false;
  pump.prepared = true;
  return true;
}
} // namespace

void pumpEvents(bool runsWhileHeld) {
  if (pump.suspended) {
    if (!runsWhileHeld) {
      pump.runsWhileHeld = false;
      releaseAllKeys();
      resumePump(noDeadline);
    } else if (pump.fedNs < minimumFeedNs) {
      resumePump(SDL_GetTicksNS() + minimumFeedNs - pump.fedNs);
    }
    pump.fedNs = 0;
    if (pump.suspended) {
      releaseMissedKeys();
    }
    return;
  }

  pump.fedNs = 0;
  pump.runsWhileHeld = runsWhileHeld && prepare();
  if (!pump.runsWhileHeld) {
    SDL_PumpEvents();
    return;
  }
  resumePump(SDL_GetTicksNS() + detectionNs);
}

void pumpHeldUntil(Uint64 targetNs) {
  const Uint64 now = SDL_GetTicksNS();
  if (!pump.suspended || now >= targetNs) {
    return;
  }
  resumePump(targetNs);
  pump.fedNs += SDL_GetTicksNS() - now;
}

bool takeEvent(SDL_Event &event) {
  while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST,
                        SDL_EVENT_LAST) > 0) {
    if (event.type == SDL_EVENT_KEY_DOWN) {
      rememberScancode(event.key);
    }
    if (event.type == SDL_EVENT_KEY_UP && undoReset(event.key)) {
      continue;
    }
    return true;
  }
  return false;
}

SDL_Window *heldWindow() {
  if (!pump.suspended) {
    return nullptr;
  }
  const GUITHREADINFO info = readThreadInfo();
  if (info.hwndMoveSize != nullptr) {
    return findWindow(info.hwndMoveSize);
  }
  if (info.hwndMenuOwner != nullptr) {
    return findWindow(info.hwndMenuOwner);
  }
  // ウインドウの内側のドラッグの除外
  return pump.frameClicked ? findWindow(info.hwndCapture) : nullptr;
}

void cancelHold(SDL_Window *window) {
  // 掴まれたウインドウが不明なら中断
  SDL_Window *held = heldWindow();
  if (held != nullptr && held != window) {
    return;
  }
  for (int step = 0; pump.suspended && step < maxCancelSteps; ++step) {
    held = heldWindow();
    if (held != nullptr) {
      SendMessageW(handleOf(held), WM_CANCELMODE, 0, 0);
    }
    resumePump(SDL_GetTicksNS() + cancelStepNs);
  }
  if (pump.suspended) {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "Teller::LoopCtrl: cannot release the held window");
  }
}
} // namespace Teller::Internal
