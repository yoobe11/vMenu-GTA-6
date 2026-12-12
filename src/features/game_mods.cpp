// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8g: the Game Mods Menu and the XML Community Menu; see game_mods.h. Credit: worldsmith by worldsmithh
// (GPL-3.0-or-later), whose source was searched for radio and audio natives.
#include "game_mods.h"

#include <string>
#include <utility>

#include "rows.h"
#include "xml_community.h"

namespace leonida::features {

namespace {

using namespace rows;

const char* const kNoRadio =
    "no radio or audio native is named in Worldsmith's source, and no trusted NativeDB entry sets a station, the "
    "volume or the play order (the trusted radio entries GET_PLAYER_RADIO_STATION_INDEX, GET_RADIO_STATION_NAME, "
    "GET_NUM_UNLOCKED_RADIO_STATIONS, IS_RADIO_RETUNING, DOES_PLAYER_VEH_HAVE_RADIO and SKIP_RADIO_FORWARD only read "
    "or skip); Leonida's Radio Menu is a page it builds at run time around its own player";
const char* const kNotYet = "not part of the PC port yet";

}  // namespace

void AddGameModsMenu(FeatureRegistry& reg) {
  const Path root{"Game Mods Menu"};
  const Path options{"Game Mods Menu", "Radio Menu", "Options"};
  const Path player{"Game Mods Menu", "Radio Menu", "Leonida Player"};
  // ---- Radio Menu (Leonida's run-time page 0x69) ----
  // menu.elf 0xa5989 gives each run-time page its list of builder case ids (one signed byte per row; the builder's
  // jump table is 0xd53b0). Page 0x69 = {-1, 0, 1, 2, 3, -2, 24, 25, 26, 27, 28} (0x1028a8): status rows, then the
  // submenus Controls, Stations & songs, Options, AirPlay, Leonida Player (cases 24..28, labels 0xd2110, pages
  // 0xc8..0xcc). Options (0xca) = {11 Radio on foot, 23 Volume} (0x1028bb); Leonida Player (0xcc) = {17, 22, 20,
  // 18, 19, 21 Shuffle, 23 Volume} (0x1028c1). Only the three keyed port rows are built (Volume once, on Options,
  // where its key belongs; Leonida shows the same variable on AirPlay and Leonida Player too). The station
  // controls, AirPlay and the rest of the Leonida Player (later features) are not built.
  reg.Add(Off(Row(options, "Radio on foot (headphones)", ItemKind::Toggle, "radioRadioOnFoot"),
              kNoRadio));  // case 11 (0xa4452), var 0x159f80 (bss)
  // case 23 (0xa428f): kind 3 (int), a = 0 | 400 << 32, b = 10 (menu.elf 0xd43f0); var 0x11a234 = 100 (.data).
  reg.Add(Off(Slider(options, "Volume (%)", 0, 400, 10, 100, "radioVolume"), kNoRadio));
  // case 21 (0xa44f2), var 0x15b238 (bss)
  reg.Add(Off(Row(player, "Shuffle", ItemKind::Toggle, "radioShuffle"),
              std::string(kNoRadio) + "; and it is a Leonida Player setting (the player is a later feature)"));
  // ---- TV Menu (run-time page 0xc6: TV M3U streaming) and the Web Browser phone app: first-release exclusions ----
  reg.Add(Off(Row(root, "TV Menu", ItemKind::Action), kNotYet));
  RowSpec web = Row(root, "Web Broweser (phone app)", ItemKind::Toggle);  // Leonida's label, as spelled
  web.init.on = true;  // var 0x11a11c = 1 (menu.elf .data)
  reg.Add(Off(std::move(web), kNotYet));
}

void AddXmlCommunityMenu(FeatureRegistry& reg) {
  const Path root{"XML Community Menu"};
  // menu.elf records 0xcd500-0xcd640: submenus onto Leonida's run-time file pages 0xc2, 0xf5, 0xf6, 0xf7, 0xba,
  // 0xbb (all but Garage's 0xf6 are also opened from the Teleport, Player Model and Object Spooner menus, where
  // they are the same pages). Task 9b: the pages are built at run time by the overlay (features/xml_community.h),
  // which points these rows at them; without it they stay disabled placeholders.
  for (const char* page : {"Teleport Menu", "Outfits", "Garage", "Model favorites", "Spooner maps", "Spooner vehicles"})
    reg.Add(Off(Row(root, page, ItemKind::Action), std::string(kXmlPageReason)));
}

}  // namespace leonida::features
