// SPDX-License-Identifier: GPL-3.0-or-later
// Input layer. Keyboard: GetAsyncKeyState polled from the script tick, plus a WH_KEYBOARD_LL hook
// that swallows the menu's navigation keys while the menu is open (a swallowed key never updates
// GetAsyncKeyState, so the hook also records key state itself). Controller: XInput, loaded
// dynamically. Control suppression: DISABLE_CONTROL_ACTION every frame while the menu is on screen (MenuVisible), and
// the low-level pad gate (pad_gate.h) engaged for as long as it is, released once the closing button is let go.
// Design follows Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; padmenu.rs, lib.rs).
#include "input.h"

#define NOMINMAX
#include <windows.h>
#include <xinput.h>

#include <array>
#include <atomic>
#include <future>
#include <optional>
#include <thread>

#include "core_stop.h"
#include "drive_input.h"
#include "joaat.h"
#include "native_queue.h"
#include "natives.h"
#include "overlay.h"
#include "pad_gate.h"

namespace leonida {

namespace {

constexpr uint64_t kPollMs = 15;
constexpr uint64_t kPadRescanMs = 1000;

// Worldsmith's per-frame list (padmenu.rs BLOCKED): the frontend and script-pad controls the menu
// navigates with, plus the phone and jump controls its buttons map to. Names are hashed as given.
constexpr std::array<const char*, 16> kBlocked = {
    "INPUT_FRONTEND_UP",     "INPUT_FRONTEND_DOWN",   "INPUT_FRONTEND_LEFT",    "INPUT_FRONTEND_RIGHT",
    "INPUT_FRONTEND_ACCEPT", "INPUT_FRONTEND_CANCEL", "INPUT_FRONTEND_LB",      "INPUT_FRONTEND_RB",
    "INPUT_SCRIPT_PAD_UP",   "INPUT_SCRIPT_PAD_DOWN", "INPUT_SCRIPT_PAD_LEFT",  "INPUT_SCRIPT_PAD_RIGHT",
    "INPUT_SCRIPT_RDOWN",    "INPUT_SCRIPT_RRIGHT",   "INPUT_PHONE",            "INPUT_JUMP"};

constexpr const char* kActionNames[kActionCount] = {"Open", "Up", "Down", "Left", "Right", "Select", "Back", "QuickCombo"};

std::optional<LogFile> g_log;
std::optional<InputMachine> g_machine;  // script thread only
std::atomic<bool> g_active{false};
std::atomic<bool> g_menu_open{false};
std::atomic<bool> g_suppress_queued{false};
std::atomic<uint32_t> g_pressed{0};  // the latest poll's edges
EdgeLatch g_latch;                   // every edge since the last TakePressed
std::array<std::atomic<uint16_t>, kKeyActionCount> g_vk{};  // read by the hook thread
std::array<std::atomic<bool>, 256> g_hook_down{};
std::array<std::atomic<bool>, 256> g_swallowed{};
uint64_t g_last_poll = 0;

std::thread g_hook_thread;
std::atomic<DWORD> g_hook_thread_id{0};

HMODULE g_xinput = nullptr;
using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
XInputGetStateFn g_get_state = nullptr;
int g_pad_index = -1;
uint64_t g_pad_rescan_at = 0;

// The pad gate's driver (pad_gate.h), script thread only. RemoveInput reaches the gate through StopPadGate(), which
// is serialised with EngageCoreGate and the gate's own calls.
uint16_t g_pad_held = 0;  // the latest poll's XInput buttons
XINPUT_GAMEPAD g_pad_state{};  // the latest poll's whole pad (Drift mode's triggers and stick), script thread only
pad_gate::GateDriver g_gate_driver;

void Note(const std::string& s) noexcept {
  try {
    if (g_log) g_log->Write(s);
  } catch (...) {
  }
}

// The foreground window belongs to this process (Worldsmith's game_focused).
bool Focused() {
  const HWND fg = GetForegroundWindow();
  if (!fg) return false;
  DWORD pid = 0;
  GetWindowThreadProcessId(fg, &pid);
  return pid == GetCurrentProcessId();
}

bool IsNavVk(DWORD vk) {
  for (size_t i = size_t(Action::Up); i < kKeyActionCount; ++i) {
    if (g_vk[i].load() == vk) return true;
  }
  return false;
}

LRESULT CALLBACK KeyboardProc(int code, WPARAM w, LPARAM l) {
  if (code == HC_ACTION) {
    const auto* k = reinterpret_cast<const KBDLLHOOKSTRUCT*>(l);
    if (!(k->flags & LLKHF_INJECTED) && k->vkCode < 256) {
      const bool down = w == WM_KEYDOWN || w == WM_SYSKEYDOWN;
      g_hook_down[k->vkCode].store(down);
      if (down) {
        // Only while the menu is on screen: open but hidden (cutscene, fade, alt-tab) the game keeps its keys.
        if (g_menu_open.load() && MenuVisible() && IsNavVk(k->vkCode) && !(k->flags & LLKHF_ALTDOWN) && Focused()) {
          g_swallowed[k->vkCode].store(true);
          return 1;
        }
      } else if (g_swallowed[k->vkCode].exchange(false)) {
        return 1;  // its key-down was swallowed, so the game must not see the release either
      }
    }
  }
  return CallNextHookEx(nullptr, code, w, l);
}

void HookThread(std::promise<bool> ready) {
  HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, &KeyboardProc, GetModuleHandleW(nullptr), 0);
  g_hook_thread_id.store(GetCurrentThreadId());
  MSG q;
  PeekMessageW(&q, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // create the queue before anyone may post WM_QUIT
  ready.set_value(hook != nullptr);
  if (!hook) return;
  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
  }
  UnhookWindowsHookEx(hook);
}

void StopHook() {
  if (g_hook_thread.joinable()) {
    // The thread's queue exists before InstallInput returns (see HookThread), so the post can only
    // fail transiently; retry for up to 2 s, then join (the thread ends once it gets WM_QUIT).
    bool posted = false;
    for (int i = 0; i < 200 && !posted; ++i) {
      posted = PostThreadMessageW(g_hook_thread_id.load(), WM_QUIT, 0, 0) != 0;
      if (!posted) Sleep(10);
    }
    if (!posted) Note("input: keyboard hook thread did not accept WM_QUIT after 2 s; joining anyway");
    g_hook_thread.join();
  }
}

void LoadXInput() {
  for (const wchar_t* name : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
    g_xinput = static_cast<HMODULE>(LoadSystemDll(name));
    if (g_xinput) {
      g_get_state = reinterpret_cast<XInputGetStateFn>(reinterpret_cast<void*>(GetProcAddress(g_xinput, "XInputGetState")));
      if (g_get_state) return;
      FreeLibrary(g_xinput);
      g_xinput = nullptr;
    }
  }
}

// Buttons of the first connected pad. Disconnected slots are only rescanned once a second: polling
// them is slow.
uint16_t ReadPad(uint64_t now) {
  g_pad_state = {};
  if (!g_get_state) return 0;
  XINPUT_STATE st{};
  if (g_pad_index >= 0) {
    if (g_get_state(static_cast<DWORD>(g_pad_index), &st) == ERROR_SUCCESS) {
      g_pad_state = st.Gamepad;
      return st.Gamepad.wButtons;
    }
    g_pad_index = -1;
    g_pad_rescan_at = now + kPadRescanMs;
    return 0;
  }
  if (now < g_pad_rescan_at) return 0;
  g_pad_rescan_at = now + kPadRescanMs;
  for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
    if (g_get_state(i, &st) == ERROR_SUCCESS) {
      g_pad_index = static_cast<int>(i);
      Note("input: controller " + std::to_string(i) + " connected");
      g_pad_state = st.Gamepad;
      return st.Gamepad.wButtons;
    }
  }
  return 0;
}

void SuppressJob() {
  g_suppress_queued.store(false);
  if (!g_menu_open.load() || !MenuVisible()) return;
  for (const char* name : kBlocked) Invoke(kDisableControlAction, 0, Joaat(name), 1);
}

void RemoveInput() {
  g_active.store(false);
  g_menu_open.store(false);
  PublishDriveInput({});  // Drift mode sees a lift once input stops
  PublishFlyInput({});    // No clip only holds once input stops
  // The game gets the pad back now (CoreStop / reload), and no later InputTick can engage again.
  if (pad_gate::StopPadGate().was_on) Note("pad: gate off");
  StopHook();
  // g_get_state is never cleared and xinput stays loaded: a script thread may still be inside
  // ReadPad, and the module is one process-wide reference (LoadLibrary on a loaded module only
  // bumps the count), so keeping it is harmless; InputTick checks g_active first.
}

void SetMenu(bool open, const char* why) {
  g_menu_open.store(open);
  Note(std::string("menu: ") + (open ? "open" : "closed") + " (" + why + ")");
}

// Drift mode's driver inputs (drive_input.h): the pad read by this poll and W / S / A / D / Space, in the game's
// default bindings. Neutral while the menu is open (its keys and buttons drive the menu) or the game is not in focus.
void PublishDrive(bool focused) {
  if (!focused || g_menu_open.load()) {
    PublishDriveInput({});
    return;
  }
  auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
  RawDrive r;
  r.lt = g_pad_state.bLeftTrigger;
  r.rt = g_pad_state.bRightTrigger;
  r.lx = g_pad_state.sThumbLX;
  r.buttons = g_pad_state.wButtons;
  r.w = down('W');
  r.s = down('S');
  r.a = down('A');
  r.d = down('D');
  r.space = down(VK_SPACE);
  PublishDriveInput(MapDriveInput(r));
}

// No clip's fly input (drive_input.h): the pad read by this poll (left stick, LB / RB, L3) and W / A / S / D, Space,
// Ctrl, Shift (from worldsmith by worldsmithh (toggles.rs) fly). Neutral under the same rule as PublishDrive: while
// the menu is open its keys and buttons drive only the menu, never the player.
void PublishFly(bool focused) {
  if (!focused || g_menu_open.load()) {
    PublishFlyInput({});
    return;
  }
  auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
  RawFly r;
  r.lx = g_pad_state.sThumbLX;
  r.ly = g_pad_state.sThumbLY;
  r.buttons = g_pad_state.wButtons;
  r.w = down('W');
  r.s = down('S');
  r.a = down('A');
  r.d = down('D');
  r.space = down(VK_SPACE);
  r.ctrl = down(VK_CONTROL);
  r.shift = down(VK_SHIFT);
  PublishFlyInput(MapFlyInput(r));
}

void Poll(uint64_t now) {
  RawInput raw;
  const bool focused = Focused();
  if (!focused) g_pad_state = {};
  if (focused) {
    for (size_t i = 0; i < kKeyActionCount; ++i) {
      const uint16_t vk = g_vk[i].load();
      raw.keys[i] = (GetAsyncKeyState(vk) & 0x8000) != 0 || g_hook_down[vk & 0xFF].load();
    }
    raw.pad = ReadPad(now);
  }
  g_pad_held = raw.pad;
  g_machine->Update(raw, now);
  uint32_t mask = 0;
  for (size_t i = 0; i < kActionCount; ++i) {
    if (g_machine->Pressed(static_cast<Action>(i))) mask |= 1u << i;
  }
  g_pressed.store(mask);
  g_latch.Add(mask);
  PublishDrive(focused);
  PublishFly(focused);
  if (!mask) return;
  const bool key_open = g_machine->Pressed(Action::Open), chord = g_machine->Pressed(Action::QuickCombo);
  if (key_open || chord) SetMenu(!g_menu_open.load(), key_open ? "keyboard open key" : "controller chord");  // one toggle per poll
  if (g_menu_open.load()) {
    for (size_t i = size_t(Action::Up); i <= size_t(Action::Back); ++i) {
      if (mask & (1u << i)) Note(std::string("input: ") + kActionNames[i]);
    }
  }
}

// Layer 2, every tick (the decisions are pad_gate::GateDriver's): engage once per open while the menu is on screen,
// then push the deadline (the dead-man switch); once it is not, release when no button is held, 1 s after at the latest.
void DriveGate(uint64_t now) {
  using pad_gate::GateDriver;
  using Engaged = pad_gate::PadGate::Engaged;
  pad_gate::PadGate& gate = pad_gate::CoreGate();
  const bool open = g_menu_open.load();
  switch (g_gate_driver.Step(now, open, open && MenuVisible(), g_pad_held, gate.engaged())) {
    case GateDriver::Act::None:
      return;
    case GateDriver::Act::Refresh:
      gate.Refresh(pad_gate::InterruptTime() + pad_gate::kHold);
      return;
    case GateDriver::Act::Release:
      if (gate.Release().was_on) Note("pad: gate off");
      return;
    case GateDriver::Act::Engage:
      break;
  }
  std::string why;
  const Engaged r = pad_gate::EngageCoreGate(pad_gate::InterruptTime() + pad_gate::kHold, &why);
  g_gate_driver.Engaged(r);  // anything but on: no new attempt until the menu is closed and opened again
  switch (r) {
    case Engaged::On:
      Note("pad: gate on (" + std::to_string(gate.site_count()) + " call sites)");
      break;
    case Engaged::AlreadyOn:
      break;
    case Engaged::Foreign:
      Note("pad: the game's pad update is not as expected (another mod holds it); the game keeps the controller "
           "while the menu is open");
      Note("pad: " + why);
      break;
    case Engaged::Failed:
      Note("pad: gate not engaged: " + why + "; the game keeps the controller while the menu is open");
      break;
    case Engaged::Unavailable:
      break;  // logged once at start (or the core is stopping)
  }
}

}  // namespace

bool InstallInput(const LogFile& log, const std::filesystem::path& data_dir, HookRegistry& hooks, std::mutex& mutex) {
  if (g_active.load() || g_hook_thread.joinable()) return false;
  g_log.emplace(log);
  const ParseResult parsed = LoadKeyMap(data_dir / L"settings.txt");  // size-capped, see keymap.h
  for (const std::string& p : parsed.problems) log.Write("input: " + p);
  for (size_t i = 0; i < kKeyActionCount; ++i) g_vk[i].store(parsed.map.vk[i]);
  g_machine.emplace(parsed.map);
  for (auto& b : g_hook_down) b.store(false);
  for (auto& b : g_swallowed) b.store(false);
  g_menu_open.store(false);
  g_suppress_queued.store(false);
  g_pressed.store(0);
  g_latch.Take();
  g_last_poll = 0;
  g_pad_index = -1;
  g_pad_rescan_at = 0;
  g_pad_held = 0;
  g_gate_driver.Reset();
  if (!g_get_state) LoadXInput();  // kept across reinstalls, see RemoveInput
  if (!g_get_state) log.Write("input: XInput is not available, the controller will not work");

  std::promise<bool> ready;
  std::future<bool> ok = ready.get_future();
  g_hook_thread = std::thread(&HookThread, std::move(ready));
  const bool hooked = ok.get();
  if (!hooked) {
    g_hook_thread.join();
    log.Write("input: keyboard hook not set: menu keys also reach the game");
  }
  {
    std::lock_guard lock(mutex);
    hooks.Add(kInputHook, &RemoveInput);
  }
  g_active.store(true);
  char buf[160];
  std::snprintf(buf, sizeof buf, "input: ready (open key 0x%x, pad chord 0x%x + 0x%x)", unsigned{parsed.map.vk[0]},
                unsigned{parsed.map.pad_hold}, unsigned{parsed.map.pad_press});
  log.Write(buf);
  return true;
}

void InputTick() noexcept {
  try {
    if (!g_active.load()) return;
    const uint64_t now = GetTickCount64();
    if (now - g_last_poll >= kPollMs) {
      g_last_poll = now;
      Poll(now);
    }
    // Suppression follows the overlay's visibility, not just the open flag: a menu hidden by a
    // cutscene, a fade or another window must not lock the player out.
    if (g_menu_open.load() && MenuVisible() && !g_suppress_queued.exchange(true)) Enqueue(&SuppressJob);
    DriveGate(now);
  } catch (...) {
  }
}

void* LoadSystemDll(const wchar_t* name) { return LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); }

bool Pressed(Action a) { return (g_pressed.load() >> static_cast<unsigned>(a)) & 1u; }

uint32_t TakePressed() { return g_latch.Take(); }

bool MenuOpen() { return g_menu_open.load(); }

void LeaveInputThreadAtProcessExit() noexcept {
  try {
    if (g_hook_thread.joinable()) g_hook_thread.detach();  // only closes the handle
  } catch (...) {
  }
}

}  // namespace leonida
