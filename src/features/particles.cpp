// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f2: the Particles Menu; see particles.h. Credit: worldsmith by worldsmithh (GPL-3.0-or-later).
#include "particles.h"

#include <string>
#include <vector>

#include "rows.h"

namespace leonida::features {

namespace {

using namespace rows;

// Task 7 (Part G): Leonida's one-shot start is menu 0x9b8e7 in helper 0x9b7db, handler ?{ps5:0x6b50fe0 |
// ps5:0x6b50510} argc 14; its looped start is menu 0x95ba1, ps5:0x6b4f030 argc 11 (arg 5 = float(FX scale) * 0.1f),
// in function 0x959e2 (called from menu 0x3e732, 0x3eb34, 0x3eb83); colours go through ps5:0x6b4f140 argc 5.
const char* const kNoPtfx =
    "the NativeDB has no START_PARTICLE_FX_* entry at any confidence for Leonida's effect starts (one-shot: menu "
    "0x9b8e7, ps5:0x6b50fe0 or ps5:0x6b50510, argc 14; looped: menu 0x95ba1, ps5:0x6b4f030 argc 11), and no particle "
    "(PTFX) native is named in Worldsmith's source";

const std::vector<std::string> kLooped = {"Off",   "Fire",      "Lightning",   "Smoke", "Sparks", "Flare",
                                          "Sparkler", "Bonfire", "Steam",     "Snow",  "Fireflies", "Butterflies",
                                          "Bees",  "Embers",    "Fountain",    "Leaves"};

}  // namespace

void AddParticlesMenu(FeatureRegistry& reg) {
  const Path root{"Particles Menu"};
  const Path more{"Particles Menu", "More particles"};
  // menu.elf t = 0x501003a0004: Cross plays the picked one-shot effect.
  reg.Add(Off(CrossAction(List(root, "One-shot FX",
                               {"Cash burst", "Flashbang", "Barrel blast", "Blood mist", "Sparks", "Firework",
                                "Feathers", "Water blast", "Cash debris"},
                               0)),
              kNoPtfx));
  reg.Add(Off(List(root, "One-shot on", {"Head", "Right hand", "Left hand", "Right foot", "Body"}, 0), kNoPtfx));
  reg.Add(Off(List(root, "Looped body FX", kLooped, 0), kNoPtfx));
  reg.Add(Off(List(root, "Car wheel trail", kLooped, 0), kNoPtfx));
  // menu.elf t = 0x1000003 (an int Leonida scales when it uses it): the raw 2..30, default 10, as shown.
  reg.Add(Off(Slider(root, "FX scale", 2, 30, 1, 10), kNoPtfx));
  // ---- More particles ----
  reg.Add(Off(List(more, "One-shot target", {"Me", "Last aimed", "My vehicle"}, 0), kNoPtfx));
  reg.Add(Off(Row(more, "Repeat one-shot", ItemKind::Toggle), kNoPtfx));
  reg.Add(Off(Slider(more, "Repeat every s", 2, 50, 1, 10), kNoPtfx));  // t = 0x1000003, raw as above
  reg.Add(Off(List(more, "Looped on last aimed", kLooped, 0), kNoPtfx));
  reg.Add(Off(List(more, "Looped on my vehicle", kLooped, 0), kNoPtfx));
  reg.Add(Off(List(more, "Loop colour", {"Natural", "Red", "Green", "Blue", "Purple", "Gold", "Rainbow"}, 0), kNoPtfx));
  // menu.elf t = 0x508003a0004: Cross places the picked looped effect.
  reg.Add(Off(CrossAction(List(more, "Place looped FX here", kLooped, 0)), kNoPtfx));
  reg.Add(Off(Row(more, "Remove placed FX", ItemKind::Action), kNoPtfx));
}

}  // namespace leonida::features
