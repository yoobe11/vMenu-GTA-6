// SPDX-License-Identifier: GPL-3.0-or-later
// The menu overlay window. Design follows Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later;
// menu.rs, docs/worldsmith-architecture.md §6): a layered, click-through, topmost window that never
// takes focus, redrawn on a timer from its own thread and presented with UpdateLayeredWindow.
#include "overlay.h"

#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

#include "config.h"
#include "core_stop.h"
#include "features.h"
#include "game_thread.h"
#include "game_window.h"
#include "input.h"
#include "lang.h"
#include "mod_shop.h"
#include "mod_shop_pages.h"
#include "model.h"
#include "mood.h"
#include "mood_read.h"
#include "native_queue.h"
#include "natives.h"
#include "render.h"
#include "self.h"
#include "settings.h"
#include "theme.h"
#include "xml_community.h"
#include "xml_store.h"

namespace leonida {

namespace {

// Natives asked each ~100 ms while the menu is open. The three hashes are Worldsmith's
// (reference/worldsmith-src core/src swap.rs, body.rs).
constexpr uint64_t kIsCutscenePlaying = 0x5729033625EDA6F2;
constexpr uint64_t kIsScreenFadedOut = 0x20D007B80AB8D37F;
constexpr uint64_t kIsPlayerSwitchInProgress = 0xAD6886E212DF34E0;

constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 16;           // ~60 Hz: the menu's motion (the highlight slide, the open-fade)
constexpr uint64_t kSlowMs = 50;        // the rest of Tick (settings, XML pages, game window checks): ~20 Hz
constexpr uint64_t kQueryMs = 100;      // how often the script thread re-asks the game
constexpr uint64_t kMoodQueryMs = 250;  // the live theme's snapshot: ~4 times a second, only while the menu is shown
constexpr uint64_t kVehicleReadMs = 1000;  // its in-vehicle read: about once a second
constexpr uint64_t kSafeMaxAgeMs = 500; // an older answer means the script thread stalled: hide
constexpr uint64_t kTopmostMs = 1000;   // how often the topmost flag is re-asserted while shown
constexpr wchar_t kClassName[] = L"leonida_menu";

std::optional<LogFile> g_log;
std::thread g_thread;
std::atomic<DWORD> g_thread_id{0};
std::atomic<HWND> g_hwnd{nullptr};  // overlay thread writes; MenuOverlayWindow reads
std::atomic<bool> g_active{false};
std::atomic<bool> g_safe{false};          // the game says drawing is fine (script thread writes)
std::atomic<uint64_t> g_safe_at{0};       // GetTickCount64 of that answer
std::atomic<bool> g_query_queued{false};
std::atomic<bool> g_visible{false};       // the window is shown (overlay thread writes)
std::atomic<uint64_t> g_last_query{0};    // script thread only
// The live theme's snapshot (mood_read.h): the script thread writes it, the overlay thread reads it. The overlay never
// calls a native.
std::mutex g_mood_mutex;
MoodInputs g_mood;          // guarded by g_mood_mutex
uint64_t g_mood_at = 0;     // guarded: GetTickCount64 of the read, 0 none yet
std::atomic<bool> g_mood_queued{false};
std::atomic<bool> g_live_theme{true};      // overlay thread writes: the Live theme is chosen (else no reads at all)
std::atomic<uint64_t> g_last_mood_query{0};  // script thread only

void Note(const std::string& s) noexcept {
  try {
    if (g_log) g_log->Write(s);
  } catch (...) {
  }
}

// ---- script thread ----

// Runs inside Pump (Invoke is only legal there). The low byte is the bool, as in Worldsmith.
void SafetyJob() {
  g_query_queued.store(false);
  const bool busy = Invoke<uint8_t>(kIsCutscenePlaying) != 0 || Invoke<uint8_t>(kIsScreenFadedOut) != 0 ||
                    Invoke<uint8_t>(kIsPlayerSwitchInProgress) != 0;
  g_safe.store(!busy);
  g_safe_at.store(GetTickCount64());
}

void MoodJob() {
  g_mood_queued.store(false);
  // The in-vehicle read about once a second (the rest ~4 times); between, its last answer. Script thread only.
  static uint64_t vehicle_at = 0;
  static bool in_vehicle = false;
  const uint64_t now = GetTickCount64();
  const bool read_vehicle = now - vehicle_at >= kVehicleReadMs;
  MoodInputs in = features::ReadMoodInputs(read_vehicle);
  if (read_vehicle) {
    vehicle_at = now;
    in_vehicle = in.in_vehicle;
  } else {
    in.in_vehicle = in_vehicle;
  }
  std::lock_guard lock(g_mood_mutex);
  g_mood = in;
  g_mood_at = GetTickCount64();
}

// ---- overlay thread ----

class Overlay {
 public:
  // The menu's rows are the feature registry's; a change only queues the row's work for the
  // script thread (features::FeatureRegistry::OnChange). The Settings rows' changes go to the
  // saved-settings controller first (Task 9a): it does the config.json I/O here, on this thread.
  // Then the XML pages' rows (Task 9b): their file I/O is here too; what touches the game is queued.
  // `theme` / `classic`: the Sunset and Classic palettes with the user's theme keys; `keys`: the user's colour keys,
  // put over the live theme's colours every frame.
  Overlay(Theme theme, Theme classic, ColourKeys keys, Language lang, const ConfigFiles& files,
          const ConfigRead& at_start)
      : theme_(std::move(theme)),
        classic_(std::move(classic)),
        live_(theme_),
        keys_(keys),
        lang_(std::move(lang)),
        menu_(features::BuildMenu(features::Features())),
        settings_(features::Features(), menu_, files, [](std::string_view s) { Note(std::string(s)); }),
        xml_(features::Features(), menu_, xml::XmlFiles(files.data_dir()), features::ProcessXmlActions(),
             [](std::string_view s) { Note(std::string(s)); }),
        // The mod shop's pages built at run time (features/mod_shop_pages.h): before the XML pages, whose ids it
        // does not share.
        shop_(features::Features(), menu_, features::ShopActions(features::mod_shop::ProcessShop()),
              [](std::string_view s) { Note(std::string(s)); }) {
    menu_.SetOnChange([this](const Change& c) {
      if (!settings_.OnChange(c) && !shop_.OnChange(c) && !xml_.OnChange(c)) features::Features().OnChange(c);
    });
    settings_.Start(at_start, clock_.Advance(GetTickCount64(), features::ScriptTicks()));
    try {  // a file system surprise at start (fix round 1, I-2) must not take the whole menu down
      xml_.Start();
    } catch (const std::exception& e) {
      Note(std::string("xml: start failed: ") + e.what() + "; the XML pages still list on opening");
    } catch (...) {
      Note("xml: start failed; the XML pages still list on opening");
    }
  }
  ~Overlay() {
    if (hwnd_ && IsWindow(hwnd_)) {
      KillTimer(hwnd_, kTimerId);
      DestroyWindow(hwnd_);
    }
  }
  void SetWindow(HWND h) { hwnd_ = h; }
  // The message loop ended on RemoveOverlay's WM_QUIT (CoreStop: a clean stop, e.g. a hot reload). Never at a crash
  // or a process exit, where this thread is simply ended.
  void StopCleanly() { settings_.Stop(); }

  void Tick() {
    const uint64_t now = GetTickCount64();
    const bool open = MenuOpen();
    const bool just_opened = open && !was_open_;
    // Load on start, the second pass of a load and the crash guard run on game time, menu open or not. They keep
    // the old ~50 ms cadence: only the drawing runs at the 16 ms timer.
    if (just_opened || now - last_slow_ >= kSlowMs) {
      last_slow_ = now;
      settings_.Tick(clock_.Advance(now, features::ScriptTicks()));
      xml_.Tick();  // a page just opened is listed again; a position read for a saved location is written
      if (open) shop_.Tick();  // the car's parts for the mod shop's pages, while one of them is open
      // The game-thread probe's summary, about every 10 s (a no-op until one is due): written here, where no game lock
      // is held, never by the detour on the game's frame path (final review I2).
      game_thread::ReportProbe();
    }
    if (just_opened) {
      TakePressed();       // drop edges from before the menu opened
      mood_.Reset(now);    // the mood the menu closed with, at once; no blend from it
    }
    was_open_ = open;
    if (!open) return Hide();
    const uint32_t bits = TakePressed();  // always drained, so a hidden menu never replays old keys

    // The game window, foreground and safe checks and its client rect: every ~50 ms, and at once on the first tick
    // after the menu opens or while the overlay is hidden. Between them the last answer stands (a window move or
    // resize may show up to ~50 ms late).
    if (just_opened || !shown_ || now - last_check_ >= kSlowMs) {
      last_check_ = now;
      game_ok_ = false;
      // Our process's biggest visible top-level window that is not an overlay (ours or Worldsmith's): game_window.h.
      const HWND game = static_cast<HWND>(FindGameWindow(hwnd_));
      const bool fg = game && GetForegroundWindow() == game && !IsIconic(game);
      const bool safe = g_safe.load() && now - g_safe_at.load() < kSafeMaxAgeMs;
      RECT rc;
      POINT origin{0, 0};
      if (fg && safe && GetClientRect(game, &rc) && ClientToScreen(game, &origin)) {
        game_ok_ = true;
        client_w_ = rc.right;
        client_h_ = rc.bottom;
        client_origin_ = origin;
      }
      if (game_ok_ && shown_ && now - last_raise_ >= kTopmostMs) Raise(now);
    }
    if (!game_ok_) return Hide();

    Apply(bits);
    const int cw = client_w_, ch = client_h_;
    const double scale = ScaleForClient(ch);

    // The look: Classic, Sunset (fixed), or Live (the mood's colours and effects, the user's colour keys over them).
    const features::ThemeSettings look = settings_.Look();
    g_live_theme.store(look.mode == ThemeMode::Live);
    const Theme* theme = look.mode == ThemeMode::Classic ? &classic_ : &theme_;
    const MenuEffects* fx = nullptr;
    bool mood_moving = false;
    // Live chosen again (after Sunset or Classic, when no reads were made): the last mood at once, then a snap to
    // the first new read, never a dip to sunny or a blend from an old mood.
    if (look.mode == ThemeMode::Live && prev_mode_ != ThemeMode::Live) mood_.Reset(now);
    prev_mode_ = look.mode;
    if (look.mode == ThemeMode::Live) {
      {
        std::lock_guard lock(g_mood_mutex);
        if (g_mood_at != 0 && g_mood_at != mood_seen_at_) {
          mood_seen_at_ = g_mood_at;
          mood_.SetInputs(g_mood, g_mood_at);
        }
      }
      const MoodFrame f = mood_.Update(now, look.effects, look.flashing);
      CopyColours(live_, f.colours);
      ApplyColourKeys(live_, keys_);
      fx_ = f.fx;
      theme = &live_;
      fx = &fx_;
      mood_moving = f.animating;
      if (f.mood != last_mood_) {
        last_mood_ = f.mood;
        Note(std::string("menu: live theme mood ") + MoodName(f.mood));
      }
    }
    const bool look_moved = look.mode != last_mode_ || mood_moving || mood_was_moving_;
    if (!shown_ || menu_.revision() != last_rev_ || scale != last_scale_ || renderer_.animating() || look_moved) {
      if (!shown_) renderer_.StartFade(now);  // hidden -> shown: the panel fades in
      if (!renderer_.Render(menu_, *theme, scale, &lang_, now, fx)) return Hide();
      last_rev_ = menu_.revision();
      last_scale_ = scale;
      last_mode_ = look.mode;
      mood_was_moving_ = mood_moving;  // one more frame after the motion stops: its final state
      dirty_ = true;
    }
    const Point p = PanelOrigin(theme_, renderer_.metrics(), cw, ch);
    POINT dst{client_origin_.x + p.x, client_origin_.y + p.y};
    if (dirty_ || !shown_ || dst.x != last_dst_.x || dst.y != last_dst_.y) {
      SIZE size{renderer_.width(), renderer_.height()};
      POINT src{0, 0};
      BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
      if (!UpdateLayeredWindow(hwnd_, nullptr, &dst, &size, static_cast<HDC>(renderer_.dc()), &src, 0, &bf, ULW_ALPHA))
        return Hide();
      last_dst_ = dst;
      dirty_ = false;
    }
    if (!shown_) {
      ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
      shown_ = true;
      g_visible.store(true);
      Raise(now);
    }
  }

 private:
  void Apply(uint32_t bits) {
    auto has = [&](Action a) { return (bits >> unsigned(a)) & 1u; };
    if (has(Action::Up)) menu_.Move(-1);
    if (has(Action::Down)) menu_.Move(1);
    if (has(Action::Left)) menu_.Adjust(-1);
    if (has(Action::Right)) menu_.Adjust(1);
    if (has(Action::Select)) menu_.Activate();
    if (has(Action::Back)) menu_.Back();
  }
  void Raise(uint64_t now) {
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    last_raise_ = now;
  }
  void Hide() {
    renderer_.Invalidate();  // shown again later: drawn in full
    g_visible.store(false);
    if (shown_) ShowWindow(hwnd_, SW_HIDE);
    shown_ = false;
  }

  Theme theme_;    // Sunset, with the user's keys
  Theme classic_;  // Classic, with the user's keys
  Theme live_;     // the live theme's frame: theme_ with the mood's colours
  ColourKeys keys_;
  MoodEngine mood_;
  MenuEffects fx_;
  uint64_t mood_seen_at_ = 0;
  Mood last_mood_ = Mood::Sunny;
  ThemeMode last_mode_ = ThemeMode::Live;
  ThemeMode prev_mode_ = ThemeMode::Live;  // the look at the last tick with the menu open
  bool mood_was_moving_ = false;
  Language lang_;
  Menu menu_;
  features::RunningClock clock_;
  features::SettingsController settings_;
  features::XmlCommunity xml_;
  features::ModShopPages shop_;
  MenuRenderer renderer_;
  HWND hwnd_ = nullptr;
  bool was_open_ = false, shown_ = false, dirty_ = true;
  uint64_t last_rev_ = 0, last_raise_ = 0;
  uint64_t last_slow_ = 0, last_check_ = 0;  // the ~50 ms parts of Tick
  bool game_ok_ = false;                      // the last check: game window found, in front, safe to draw
  int client_w_ = 0, client_h_ = 0;           // and its client area
  POINT client_origin_{0, 0};
  double last_scale_ = 0;
  POINT last_dst_{0, 0};
};

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
  try {
    switch (msg) {
      case WM_TIMER:
        if (w == kTimerId) {
          if (auto* o = reinterpret_cast<Overlay*>(GetWindowLongPtrW(h, GWLP_USERDATA))) o->Tick();
        }
        return 0;
      case WM_NCHITTEST:
        return HTTRANSPARENT;
      case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
      case WM_ERASEBKGND:
        return 1;
      case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
  } catch (...) {
    Note("menu: overlay window procedure threw an exception");
  }
  return DefWindowProcW(h, msg, w, l);
}

HMODULE ThisModule() {
  HMODULE m = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCWSTR>(&WndProc), &m);
  return m;
}

void ThreadMain(std::promise<bool> ready, std::filesystem::path data_dir) {
  bool signalled = false;
  HMODULE mod = ThisModule();
  bool registered = false;
  try {
    // Task 9a: Leonida v0.6's files, read once here (this thread, never the script thread). A file at the
    // place up to v0.5b is moved first; config.json gives the theme and the Settings rows' start state.
    const ConfigFiles files(data_dir);
    for (const std::string& line : files.MigrateOldFiles()) Note(line);
    for (const std::string& line : files.RemoveStrayTemps()) Note(line);
    const ConfigRead config = files.Read();
    std::string problems;
    const bool have = config.status == ConfigRead::Status::Ok;
    Theme theme = have ? ThemeFromConfig(config.object, &problems) : DefaultTheme();
    Theme classic = have ? ThemeFromConfig(config.object, nullptr, Palette::Classic) : PaletteTheme(Palette::Classic);
    const ColourKeys keys = have ? ColourKeysFromConfig(config.object) : ColourKeys{};
    for (size_t b = 0, e; b < problems.size(); b = e + 1) {
      e = problems.find('\n', b);
      if (e == std::string::npos) e = problems.size();
      if (e > b) Note(problems.substr(b, e - b));
    }
    LanguageLoad lang_status;
    Language lang = Language::Load(files.language_json(), &lang_status);
    for (const std::string& line : LanguageLogLines(lang_status)) Note(line);
    features::SetLanguageStatus(LanguageStatusText(lang_status));
    // Destroyed on this thread, after the window.
    auto overlay = std::make_unique<Overlay>(std::move(theme), std::move(classic), keys, std::move(lang), files, config);

    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = &WndProc;
    wc.hInstance = mod;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = kClassName;
    registered = RegisterClassExW(&wc) != 0;
    if (!registered) {
      Note("menu: overlay window class not registered (error " + std::to_string(GetLastError()) + ")");
    } else {
      HWND hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                                  kClassName, L"Yoobe Menu", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, mod, nullptr);
      if (!hwnd) {
        Note("menu: overlay window not created (error " + std::to_string(GetLastError()) + ")");
      } else {
        overlay->SetWindow(hwnd);
        g_hwnd.store(hwnd);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(overlay.get()));
        SetTimer(hwnd, kTimerId, kTimerMs, nullptr);
        MSG q;
        PeekMessageW(&q, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // create the queue before anyone may post WM_QUIT
        g_thread_id.store(GetCurrentThreadId());
        ready.set_value(true);
        signalled = true;
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
          TranslateMessage(&msg);
          DispatchMessageW(&msg);
        }
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        g_hwnd.store(nullptr);
        overlay->StopCleanly();  // the crash guard: a reload is not a crash (final review M3)
      }
    }
    overlay.reset();  // window, DIB section, DC and fonts all go here, on their own thread
  } catch (...) {
    Note("menu: overlay thread threw an exception");
  }
  g_hwnd.store(nullptr);
  if (registered) UnregisterClassW(kClassName, mod);
  if (!signalled) {
    try {
      ready.set_value(false);
    } catch (...) {
    }
  }
}

void RemoveOverlay() {
  features::SetMenuShownQuery(nullptr);
  g_active.store(false);
  g_visible.store(false);
  if (!g_thread.joinable()) return;
  // The queue exists before InstallMenuOverlay returns, so a failed post is transient; retry for
  // up to 2 s, then join (the loop ends once the thread gets WM_QUIT).
  bool posted = false;
  for (int i = 0; i < 200 && !posted; ++i) {
    posted = PostThreadMessageW(g_thread_id.load(), WM_QUIT, 0, 0) != 0;
    if (!posted) Sleep(10);
  }
  if (!posted) Note("menu: overlay thread did not accept WM_QUIT after 2 s; joining anyway");
  g_thread.join();
}

}  // namespace

bool InstallMenuOverlay(const LogFile& log, const std::filesystem::path& data_dir, HookRegistry& hooks,
                        std::mutex& mutex) {
  if (g_active.load() || g_thread.joinable()) return false;
  g_log.emplace(log);
  g_safe.store(false);
  g_safe_at.store(0);
  g_visible.store(false);
  g_query_queued.store(false);
  g_last_query.store(0);
  g_mood_queued.store(false);
  g_last_mood_query.store(0);
  g_live_theme.store(true);
  {
    std::lock_guard lock(g_mood_mutex);
    g_mood = MoodInputs{};
    g_mood_at = 0;
  }
  g_thread_id.store(0);

  std::promise<bool> ready;
  std::future<bool> ok = ready.get_future();
  g_thread = std::thread(&ThreadMain, std::move(ready), data_dir);
  if (!ok.get()) {
    g_thread.join();
    log.Write("menu: overlay window not created: the menu will not be drawn");
    return false;
  }
  {
    std::lock_guard lock(mutex);
    hooks.Add(kOverlayHook, &RemoveOverlay);
  }
  g_active.store(true);
  // Misc Menu > Time while menu is open asks this on the script thread (an atomic read).
  features::SetMenuShownQuery(&MenuVisible);
  log.Write("menu: overlay ready (drawn over the game window while the menu is open)");
  return true;
}

bool MenuVisible() { return g_active.load() && g_visible.load(); }

void* MenuOverlayWindow() { return g_hwnd.load(); }

void MenuOverlayTick() noexcept {
  try {
    if (!g_active.load() || !MenuOpen()) return;
    const uint64_t now = GetTickCount64();
    if (now - g_last_query.load() >= kQueryMs && !g_query_queued.exchange(true)) {
      g_last_query.store(now);
      Enqueue(&SafetyJob);
    }
    // The live theme's reads: only while the menu is shown with the Live theme.
    if (g_visible.load() && g_live_theme.load() && now - g_last_mood_query.load() >= kMoodQueryMs &&
        !g_mood_queued.exchange(true)) {
      g_last_mood_query.store(now);
      Enqueue(&MoodJob);
    }
  } catch (...) {
  }
}

void LeaveOverlayThreadAtProcessExit() noexcept {
  try {
    if (g_thread.joinable()) g_thread.detach();  // only closes the handle
  } catch (...) {
  }
}

}  // namespace leonida
