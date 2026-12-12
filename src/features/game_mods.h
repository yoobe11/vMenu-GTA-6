// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8g: Leonida v0.6's Game Mods Menu and XML Community Menu (docs/leonida-features.md Part C). Labels and
// order from the v0.6 menu (Task 2's menu tree); the Radio Menu rows' shapes from Leonida's run-time page
// builder in menu.elf.
//
// Game Mods Menu (Radio Menu, TV Menu, Web Broweser (phone app)):
//  - Radio Menu is a page Leonida builds at run time. Its three port rows with config keys (CONFIG.md:
//    Radio on foot (headphones) radioRadioOnFoot, Volume (%) radioVolume, Shuffle radioShuffle) are built
//    with Leonida's shapes on Leonida's subpages (Options: Radio on foot, Volume; Leonida Player: Shuffle), but
//    unavailable: Worldsmith's source (by worldsmithh, GPL-3.0-or-later) names no radio or audio native. Its
//    other run-time rows (controls, stations, songs, AirPlay, the rest of the Leonida Player) are not built:
//    AirPlay and the Leonida Player are later features and the station rows need the same natives.
//  - TV Menu (TV M3U streaming) and the Web Browser phone app (LeonidaWebServer) are not part of the first PC
//    release: unavailable.
// XML Community Menu: six pages that list the community files of xml/<kind>/. Task 9b: the rows here are
// placeholders that the overlay's XML pages (features/xml_community.h) turn into entries onto pages it builds at
// run time; nothing here reads a file.
// Nothing here calls a native or changes the game.
#pragma once
#include "registry.h"

namespace leonida::features {

void AddGameModsMenu(FeatureRegistry& reg);
void AddXmlCommunityMenu(FeatureRegistry& reg);

}  // namespace leonida::features
