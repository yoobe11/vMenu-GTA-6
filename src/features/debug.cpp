// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f3: the Debug Menu; see debug.h. Credit: worldsmith by worldsmithh (GPL-3.0-or-later).
#include "debug.h"

#include <string>
#include <vector>

#include "misc.h"
#include "rows.h"

namespace leonida::features {

namespace {

using namespace rows;

// Task 8 (NativeDB rows): the reasons name Leonida's calls (menu.elf addresses; reference/leonida-calls) and the
// NativeDB entries that are missing or not trusted.
const char* const kHud =
    "shows the game's own HUD message (help text, feed, banner or objective): the call data ties only Objective text "
    "and Clear help and objective to calls (menu 0x445c, ps5:0x6d62180 argc 0 or ps5:0x6d62260 argc 1 (0), two "
    "handlers at one join; menu 0x4335, ps5:0x6d52620 argc 1 (4)), and no trusted NativeDB entry shows or clears a "
    "HUD message (BEGIN_TEXT_COMMAND_* and THEFEED_* have no entry; _SHOW_OBJECTIVE_TEXT is scout-high and "
    "_UILOG_PRINT_CACHED_OBJECTIVE / _UILOG_CLEAR_CACHED_OBJECTIVE are guide, all untrusted)";
const char* const kSound =
    "no trusted NativeDB entry plays a sound (PLAY_SOUND_FRONTEND has no entry; VI_RELEASE_SOUND and "
    "_PLAY_SOUND_FROM_SCRIPTED_PED_AMBIENT_SPEECH are untrusted), and the call data ties no call to this row";
const char* const kTexture =
    "draws the game's own textures: no trusted NativeDB entry draws a sprite (DRAW_SPRITE has no entry; the trusted "
    "texture-dictionary entries REQUEST_STREAMED_TXD, HAS_STREAMED_TXD_LOADED and DOES_STREAMED_TXD_EXIST only load "
    "or check one); Leonida builds this page at run time from its own tables";

// A preview row: menu state only, it changes nothing in the game (so ResetAll never counts it).
RowSpec Preview(RowSpec s) {
  s.apply = [](const RowValue&) {};
  s.engaged = [] { return false; };
  return s;
}

}  // namespace

void AddDebugMenu(FeatureRegistry& reg) {
  const Path root{"Debug Menu"};
  const Path preview{"Debug Menu", "Preview"};
  const Path sub{"Debug Menu", "Preview", "Sub Menu"};
  const Path notify{"Debug Menu", "Notification Menu"};
  const Path textures{"Debug Menu", "Textures"};
  const Path nav{"Debug Menu", "Navigation"};

  // ---- Preview (menu.elf .data 0x11a0c0..0x11a0d8: 0, 1, 50, 25, 0, 1, 0) ----
  std::vector<int> values;
  // ---- Toggles ----
  values.push_back(reg.Add(Preview(Row(preview, "Toggle", ItemKind::Toggle))));
  {
    RowSpec s = Row(preview, "Toggle (on by default)", ItemKind::Toggle);
    s.init.on = true;
    values.push_back(reg.Add(Preview(std::move(s))));
  }
  // ---- Sliders ----
  values.push_back(reg.Add(Preview(Slider(preview, "Int slider", 0, 100, 5, 50))));
  // menu.elf t = 0x2000003: the raw 0..100, default 25, as recorded.
  values.push_back(reg.Add(Preview(Slider(preview, "Float slider", 0, 100, 5, 25))));
  values.push_back(reg.Add(Preview(Slider(preview, "Signed slider", -10, 10, 1, 0))));
  // ---- Lists ----
  values.push_back(reg.Add(Preview(List(preview, "List", {"Low", "Medium", "High", "Ultra"}, 1))));
  // ---- Other ----
  reg.Add(Off(Row(preview, "Action (plays a sound)", ItemKind::Action), kSound));
  values.push_back(reg.Add(Preview(Row(sub, "Nested toggle", ItemKind::Toggle))));
  {
    RowSpec s = Row(sub, "Depth", ItemKind::Info);
    s.info = [] { return std::string("2"); };  // menu.elf d = 0xd94d1: a fixed text
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(preview, "Info", ItemKind::Info);
    s.info = [] { return std::string("v0.6"); };  // menu.elf d = 0xe057a: a fixed text
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Preview(Row(preview, "Reset preview values", ItemKind::Action));
    s.resets = values;
    reg.Add(std::move(s));
  }

  // ---- Notification Menu ----
  for (const char* label : {"Help text", "Help text, timed 10 s", "Ticker", "Toast", "Toast, skinny", "Toast, special",
                            "Game update banner", "Central message", "Objective text", "Clear help and objective"})
    reg.Add(Off(Row(notify, label, ItemKind::Action), kHud));

  // ---- ESP: Leonida's same ESP page as the Misc Menu's (page 0x1c) ----
  AddEspRows(reg, {"Debug Menu", "ESP"});

  // ---- Media ----
  reg.Add(Off(Row(root, "Sounds", ItemKind::Action),
              std::string(kSound) + "; Leonida builds this page at run time from its 68 sound names"));
  for (const char* label : {"Blips", "Images", "Animated"}) reg.Add(Off(Row(textures, label, ItemKind::Action), kTexture));

  // ---- Navigation (menu.elf .data 0x11a114 = 1, 0x11a118 = 1; 0x184f80 is bss) ----
  {
    RowSpec s = Preview(Row(nav, "Remember submenu rows", ItemKind::Toggle));
    s.init.on = true;
    s.remember_rows = true;
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(nav, "Search this page (R3)", ItemKind::Toggle);
    s.init.on = true;
    reg.Add(Off(std::move(s),
                "needs on-screen text entry (tap R3, type part of a row's name), which the PC menu does not have yet"));
  }
  reg.Add(Off(Row(nav, "Button hints", ItemKind::Toggle),
              "Leonida's hint strip shows the PS5 buttons; the PC menu's keys can be remapped (settings.txt) and it has "
              "no hint strip yet"));
}

}  // namespace leonida::features
