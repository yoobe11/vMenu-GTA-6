// SPDX-License-Identifier: GPL-3.0-or-later
// Task 3 (NativeDB rows): Leonida v0.6's weapon table, as data (names and hashes only, each with the menu address
// it was read from; no Leonida bytes). Source: the v0.6 menu ELF (docs/leonida-features.md Part G inputs):
//  - the weapon records at menu 0xef550: 111 records of 28 bytes. Field 0 is the weapon hash Leonida gives: its Give
//    weapon code reads it at menu 0x185aa (record (var 0x1582d8 - 1) * 0x1c) and checks it with its owns-weapon
//    helper menu 0x60ce9 (ps5:0x6d791b0, argc 5). The name is the string at menu 0xf0180 + the record's u16 at +0x16
//    (Leonida's page builder reads it the same way, menu 0xa38cd-0xa38e4); "&amp;" is written "&" here.
//  - the categories at menu 0x1034a0: 14 records of 12 bytes (u16 first record, u16 count, u32 name offset from
//    menu 0xf0180), which Leonida's category page maps a row through (menu 0xa5736). Each record's own category byte
//    (+0x18) agrees with this table.
// Cross-check: all 20 weapon hashes of Worldsmith's people.rs (WEAPONS and LONG) are field 0 of a record here.
#pragma once
#include <cstddef>
#include <cstdint>

namespace leonida::features::weapon_table {

struct Weapon {
  const char* name;
  uint32_t hash;  // field 0 of the record
};

struct Category {
  const char* name;
  size_t first;  // index into kWeapons
  size_t count;
};

// In Leonida's order (record order).
inline constexpr Weapon kWeapons[] = {
    {"Duke 1922", 0x63701876},  // menu 0xef550
    {"Fairview Kalinga .50", 0x29EB8AE0},  // menu 0xef56c
    {"Girardi ES18", 0xB46F4EFE},  // menu 0xef588
    {"Girardi ES9", 0x362C337E},  // menu 0xef5a4
    {"Klose K17", 0x5875B5DC},  // menu 0xef5c0
    {"Klose K17 MCD", 0x58A6DAA2},  // menu 0xef5dc
    {"Schlamm DRX", 0x9FCAD864},  // menu 0xef5f8
    {"Scorpio Nipper .38", 0xA0F6D6A7},  // menu 0xef614
    {"Duke Mustang .357", 0x63900E61},  // menu 0xef630
    {"Hawk & Little .38", 0xB0942FB7},  // menu 0xef64c
    {"Hawk & Little Morgan", 0x796A1F2A},  // menu 0xef668
    {"Scorpio Akulus", 0xA96D4140},  // menu 0xef684
    {"Wortham WCR1", 0x40C2BFB8},  // menu 0xef6a0
    {"AdB PD-90", 0x78F78BAD},  // menu 0xef6bc
    {"BZI Vatra", 0x5EA6E528},  // menu 0xef6d8
    {"Deever Tech DSG", 0x3B209582},  // menu 0xef6f4
    {"Schlamm DW-9", 0x42A2194A},  // menu 0xef710
    {"Vom Feuer VF5", 0x9B877501},  // menu 0xef72c
    {"Vom Feuer VF5C", 0xEDDA1BF8},  // menu 0xef748
    {"Wortham W-10", 0x241C85A2},  // menu 0xef764
    {"Zhang Wu Type 9", 0x817F229B},  // menu 0xef780
    {"Fortune & Son Gorse 425", 0x73C0E6BD},  // menu 0xef79c
    {"Fortune & Son Moreland 850", 0xF238661C},  // menu 0xef7b8
    {"Girardi AZ1200", 0x2E40179C},  // menu 0xef7d4
    {"Girardi Super400", 0xA4C51AAE},  // menu 0xef7f0
    {"Girardi Verro", 0x218CBD7D},  // menu 0xef80c
    {"Goodwin Comshot 12", 0x8A47693C},  // menu 0xef828
    {"Kozlov KVGA-12", 0x62315124},  // menu 0xef844
    {"Mason & Keen Longshot", 0x6EE185AC},  // menu 0xef860
    {"Mason & Keen Shortstraw", 0xDD26FA33},  // menu 0xef87c
    {"Shrewsbury Drifter", 0x3A7F4DE1},  // menu 0xef898
    {"Shrewsbury Hobo", 0xF6A49C8C},  // menu 0xef8b4
    {"AdB FRA", 0xD20C3144},  // menu 0xef8d0
    {"Duke 556", 0x298D4E30},  // menu 0xef8ec
    {"Hillinger Heathen", 0x1CDD313E},  // menu 0xef908
    {"Kozlov Hind", 0x01B42DD9},  // menu 0xef924
    {"Kozlov KZ-59", 0x5DD5E66D},  // menu 0xef940
    {"Vom Feuer VF-G1", 0xB371B958},  // menu 0xef95c
    {"Hawk & Little Mediator", 0xE685E32F},  // menu 0xef978
    {"Hillinger M306", 0xACBF3E81},  // menu 0xef994
    {"Hillinger M306 TMR", 0xCF339C0D},  // menu 0xef9b0
    {"Wortham W-14", 0x77080F3E},  // menu 0xef9cc
    {"Wortham W-22", 0x5694B416},  // menu 0xef9e8
    {"Fairview FF-50", 0xF6F083A9},  // menu 0xefa04
    {"Fairview FF-SR", 0x2F824957},  // menu 0xefa20
    {"Fortune & Son Laird 350", 0x13A8DC79},  // menu 0xefa3c
    {"Shrewsbury SM-69", 0x3DB03763},  // menu 0xefa58
    {"Shrewsbury SMS-01", 0xC4E9D4ED},  // menu 0xefa74
    {"AdB M350", 0xD1882243},  // menu 0xefa90
    {"Goodwin LMG 6", 0xF2FB85F4},  // menu 0xefaac
    {"Arras Bullhead", 0x9C7767FE},  // menu 0xefac8
    {"Deever Tech GLR40", 0x7115D13A},  // menu 0xefae4
    {"Hauners H-AT", 0x1FEF3CBD},  // menu 0xefb00
    {"Hauners H-AT Homing", 0x5DDF8E20},  // menu 0xefb1c
    {"Hillinger Boomer", 0x9A605B86},  // menu 0xefb38
    {"Flash Grenade", 0x82ACE2D4},  // menu 0xefb54
    {"Frag Grenade", 0xC24E18BF},  // menu 0xefb70
    {"Molotov", 0x517AB3F0},  // menu 0xefb8c
    {"Sticky Bomb", 0x25EAE03C},  // menu 0xefba8
    {"Arcade Assault Rifle", 0xA13BCF8E},  // menu 0xefbc4
    {"Arcade Pistol", 0x7F0243FE},  // menu 0xefbe0
    {"Arcade Shotgun (?)", 0xE33BF980},  // menu 0xefbfc
    {"Arras Flasher", 0xCECD88AB},  // menu 0xefc18
    {"Coil Shocker", 0xF591E1D5},  // menu 0xefc34
    {"Aluminum Bat", 0xA856495A},  // menu 0xefc50
    {"Baseball Bat", 0x29E48687},  // menu 0xefc6c
    {"Baton", 0x304358ED},  // menu 0xefc88
    {"Brass Knuckles", 0xE9578D10},  // menu 0xefca4
    {"Bushcraft Knife", 0x8D6185FC},  // menu 0xefcc0
    {"Chef's Knife", 0x98E79C22},  // menu 0xefcdc
    {"Claw Hammer", 0xF59F9D17},  // menu 0xefcf8
    {"Cleaver", 0xD5B28DE0},  // menu 0xefd14
    {"Club Hammer", 0x92B24A47},  // menu 0xefd30
    {"Combat Knife", 0x4969611C},  // menu 0xefd4c
    {"Crowbar", 0xD39BACD9},  // menu 0xefd68
    {"Diving Knife", 0xEC26DA4A},  // menu 0xefd84
    {"EDC Knife", 0xBB98E9A9},  // menu 0xefda0
    {"Fillet Knife", 0x1F1A340C},  // menu 0xefdbc
    {"Hunting Knife", 0x6B992EEE},  // menu 0xefdd8
    {"Machete", 0xED6E6008},  // menu 0xefdf4
    {"Mallet", 0x72E7B75C},  // menu 0xefe10
    {"Pipe", 0x2EDAFB4B},  // menu 0xefe2c
    {"Pipe Wrench", 0xDC972F17},  // menu 0xefe48
    {"Pool Cue", 0x25DCBACC},  // menu 0xefe64
    {"Shovel", 0xFB1F3128},  // menu 0xefe80
    {"Sledgehammer", 0x027DF103},  // menu 0xefe9c
    {"Spade", 0x44B3E022},  // menu 0xefeb8
    {"Survival Knife", 0xA17B7528},  // menu 0xefed4
    {"Switchblade", 0x3DEF9F33},  // menu 0xefef0
    {"Torque Wrench", 0xC64CC482},  // menu 0xeff0c
    {"Vegetable Knife", 0x8A545EC9},  // menu 0xeff28
    {"Wrench", 0x6531E559},  // menu 0xeff44
    {"Basketball", 0x665A20B5},  // menu 0xeff60
    {"Driver", 0x0208AC5F},  // menu 0xeff7c
    {"Easter Egg", 0xB77A8708},  // menu 0xeff98
    {"Football", 0x300AEA9F},  // menu 0xeffb4
    {"Iron", 0x2B14D923},  // menu 0xeffd0
    {"Mini Football", 0x9BFBEA47},  // menu 0xeffec
    {"Mini Putter", 0x74FBF8D2},  // menu 0xf0008
    {"Putter", 0x1D1EABBB},  // menu 0xf0024
    {"Tennis Racket", 0x7B806ACE},  // menu 0xf0040
    {"Volleyball", 0xC35C9BF1},  // menu 0xf005c
    {"Wedge", 0x6D3C24F6},  // menu 0xf0078
    {"Wheee Disc", 0x48281305},  // menu 0xf0094
    {"Binoculars", 0x9B1C613C},  // menu 0xf00b0
    {"Camera", 0xA6023444},  // menu 0xf00cc
    {"Fishing Rod", 0xCCCA787D},  // menu 0xf00e8
    {"Flashlight", 0xEBA4BBDE},  // menu 0xf0104
    {"Gas Can", 0xA2FB1CAE},  // menu 0xf0120
    {"High-Tech Binoculars", 0xA120AF7B},  // menu 0xf013c
    {"Metal Detector", 0xD17E2826},  // menu 0xf0158
};

inline constexpr Category kCategories[] = {
    {"Pistols", 0, 8},  // menu 0x1034a0
    {"Revolvers", 8, 5},  // menu 0x1034ac
    {"Submachine Guns", 13, 8},  // menu 0x1034b8
    {"Shotguns", 21, 11},  // menu 0x1034c4
    {"Assault Rifles", 32, 6},  // menu 0x1034d0
    {"Tactical Rifles", 38, 5},  // menu 0x1034dc
    {"Sniper Rifles", 43, 5},  // menu 0x1034e8
    {"Machine Guns", 48, 2},  // menu 0x1034f4
    {"Launchers", 50, 5},  // menu 0x103500
    {"Explosives", 55, 4},  // menu 0x10350c
    {"Special", 59, 5},  // menu 0x103518
    {"Melee", 64, 28},  // menu 0x103524
    {"Sports", 92, 12},  // menu 0x103530
    {"Equipment", 104, 7},  // menu 0x10353c
};

}  // namespace leonida::features::weapon_table
