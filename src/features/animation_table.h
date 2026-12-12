// SPDX-License-Identifier: GPL-3.0-or-later
// Task 6 (NativeDB rows): Leonida v0.6's animation tables, as data (names and hashes only, each with the menu address
// it was read from; no Leonida bytes). Source: the v0.6 menu ELF (docs/leonida-features.md Part G inputs). The names
// are the option strings of the rows that index the tables ("&amp;" is written "&" here).
//  - Scenarios: 11 u32 scenario hashes at menu 0x102220. Case 3 of Leonida's face/scenario/voice action helper (menu
//    0x959e2, reached from the action dispatcher at menu 0x3e72e for action 0x503) reads entry (var 0x184254 * 4), the
//    Scenario row's list index (row record menu 0xc91b0, options menu 0xc9050), and passes it as arg 1 of ps5:0x6d42870
//    argc 8 (Leonida call at menu 0x95cf1). The word after the 11th (0x191919FF) is a colour, not a 12th scenario.
//  - Walk styles: 17 u32 mood hashes at menu 0xfbb90, read at menu 0x12320 by var 0x1535c8 (Walk style (mood), options
//    menu 0xc5db0) and passed to ps5:0x6c516e0 argc 7 (menu 0x12353). Entry 0 ("Off") is 0.
//  - Face dicts: 5 u32 dict hashes at menu 0x102030 (Face dict, var 0x184250, options menu 0xc9020); the first-clip
//    bytes at menu 0x10201c (0, 26, 55, 90, 103, 115) split the 115 u32 clip hashes at menu 0x102050. Leonida's Play
//    face clip (case 2 of menu 0x959e2) plays clip (first[dict] + Face clip # - 1).
//  - Quick animations: 67 records of 16 bytes at menu 0xbda30 {u32 dict, u32 page, char* name}. The page builder counts
//    a Quick page's rows by the page field (menu 0xa5288-0xa52b9); the Quick pages are the Animations page's submenus
//    Dances .. Fun (menu records 0xc61b0, 0xc61f0, 0xc6230, 0xc6270, 0xc62b0, page byte 0..4 in their t). A Quick row
//    plays record (row - 0x10) (menu 0x1cd8a-0x1cdae and menu 0x4a502-0x4a519) with clip 0 through menu 0x71805.
//  - Paired animations: 10 records of 16 bytes at menu 0xbd4a0 {u32 dict, u32 dict, char* name} (the Paired (ready)
//    page, menu record 0xc60f0). Menu 0x7181e takes the first dict when bit 4 of byte +0x294 of the player's game
//    object (Leonida memory read, menu 0x7186b) is set, else the second.
// Not here: the "All animations" pages (14 categories, 70,119 clips by their labels) are not in the menu ELF. They are
// Leonida's data.bin table ("LDT1", 0xAD200 bytes), which the menu checks at menu 0x46b0c-0x46b44.
#pragma once
#include <cstddef>
#include <cstdint>

namespace leonida::features::animation_table {

struct Scenario {
  const char* name;
  uint32_t hash;  // scenario hash, arg 1 of Leonida's ps5:0x6d42870 call
};

struct WalkStyle {
  const char* name;
  uint32_t mood;  // 0 = Off
};

struct FaceDict {
  const char* name;
  uint32_t dict;
  size_t first;  // index into kFaceClips
  size_t count;
};

struct QuickAnim {
  const char* name;
  uint32_t dict;  // played with clip 0
  uint32_t page;  // index into kQuickPages
};

struct PairedAnim {
  const char* name;
  uint32_t dict_flag_set;    // +0: taken when the player object's +0x294 bit 4 is set
  uint32_t dict_flag_clear;  // +4: taken otherwise
};

inline constexpr Scenario kScenarios[] = {
    {"Smoke", 0x9C6DD335},  // menu 0x102220
    {"Arms crossed", 0x03F4C5C7},  // menu 0x102224
    {"Wait", 0x27800188},  // menu 0x102228
    {"Phone", 0x0681068A},  // menu 0x10222c
    {"Stand", 0xE6B77638},  // menu 0x102230
    {"Sit ground", 0xA1D77BBF},  // menu 0x102234
    {"Sit + phone", 0x14B8208E},  // menu 0x102238
    {"Lean + phone", 0x21E44859},  // menu 0x10223c
    {"Lean wall", 0xF0BC5E67},  // menu 0x102240
    {"Sit ground 2", 0x889397D6},  // menu 0x102244
    {"Lean wall 2", 0x3A3DEBC6},  // menu 0x102248
};

inline constexpr WalkStyle kWalkStyles[] = {
    {"Off", 0x00000000},  // menu 0xfbb90
    {"Angry", 0x502D5CE1},  // menu 0xfbb94
    {"Agitated", 0x03A85399},  // menu 0xfbb98
    {"Furious", 0x0AFCB0BE},  // menu 0xfbb9c
    {"Cautious", 0xAC96F5CC},  // menu 0xfbba0
    {"Excited", 0x1D903E27},  // menu 0xfbba4
    {"Nervous", 0xD8675EA5},  // menu 0xfbba8
    {"Relaxed", 0x6E528256},  // menu 0xfbbac
    {"Anxious", 0x441CFF7B},  // menu 0xfbbb0
    {"Scared", 0xD7B5370A},  // menu 0xfbbb4
    {"Panic", 0x0A30508D},  // menu 0xfbbb8
    {"Curious", 0x0B104905},  // menu 0xfbbbc
    {"Brave", 0x1824D3D8},  // menu 0xfbbc0
    {"Combat", 0x11E5D404},  // menu 0xfbbc4
    {"WTF", 0xDF53FB4D},  // menu 0xfbbc8
    {"Shocked (Lucia)", 0xE9CB5DE5},  // menu 0xfbbcc
    {"Sexy (Lucia)", 0xD089DDCA},  // menu 0xfbbd0
};

inline constexpr FaceDict kFaceDicts[] = {
    {"Lucia mood (26)", 0xE9C742BD, 0, 26},  // menu 0x102030; first / count: menu 0x10201c, 0x10201d
    {"Jason mood (29)", 0x72A81D99, 26, 29},  // menu 0x102034; first / count: menu 0x10201d, 0x10201e
    {"Lucia layer (35)", 0xC182D00B, 55, 35},  // menu 0x102038; first / count: menu 0x10201e, 0x10201f
    {"Lucia 1-shot (13)", 0x95B11155, 90, 13},  // menu 0x10203c; first / count: menu 0x10201f, 0x102020
    {"Jason 1-shot (12)", 0xBA93031A, 103, 12},  // menu 0x102040; first / count: menu 0x102020, 0x102021
};

// Clip hashes of all five dicts, in dict order (kFaceDicts[i].first .. first + count - 1).
inline constexpr uint32_t kFaceClips[] = {
    0x024BF420,  // menu 0x102050 (Lucia mood (26) #1)
    0x0F982050,  // menu 0x102054 (Lucia mood (26) #2)
    0x1B113B02,  // menu 0x102058 (Lucia mood (26) #3)
    0x31D4F2E7,  // menu 0x10205c (Lucia mood (26) #4)
    0x425738C4,  // menu 0x102060 (Lucia mood (26) #5)
    0x44DEAA9F,  // menu 0x102064 (Lucia mood (26) #6)
    0x49E7B93F,  // menu 0x102068 (Lucia mood (26) #7)
    0x565674DE,  // menu 0x10206c (Lucia mood (26) #8)
    0x61D21E94,  // menu 0x102070 (Lucia mood (26) #9)
    0x673B5939,  // menu 0x102074 (Lucia mood (26) #10)
    0x68556985,  // menu 0x102078 (Lucia mood (26) #11)
    0x754584B9,  // menu 0x10207c (Lucia mood (26) #12)
    0x7F9C953D,  // menu 0x102080 (Lucia mood (26) #13)
    0x8505FC38,  // menu 0x102084 (Lucia mood (26) #14)
    0x89201BE0,  // menu 0x102088 (Lucia mood (26) #15)
    0x8EA511B4,  // menu 0x10208c (Lucia mood (26) #16)
    0x977DE310,  // menu 0x102090 (Lucia mood (26) #17)
    0x9F23FAC2,  // menu 0x102094 (Lucia mood (26) #18)
    0xA2CA1F1D,  // menu 0x102098 (Lucia mood (26) #19)
    0xAA892AD5,  // menu 0x10209c (Lucia mood (26) #20)
    0xB668B6BF,  // menu 0x1020a0 (Lucia mood (26) #21)
    0xBA173DD2,  // menu 0x1020a4 (Lucia mood (26) #22)
    0xC1F2002A,  // menu 0x1020a8 (Lucia mood (26) #23)
    0xD2125B0C,  // menu 0x1020ac (Lucia mood (26) #24)
    0xDD224F94,  // menu 0x1020b0 (Lucia mood (26) #25)
    0xF74B725C,  // menu 0x1020b4 (Lucia mood (26) #26)
    0x0BA5B1A8,  // menu 0x1020b8 (Jason mood (29) #1)
    0x10AE4CD7,  // menu 0x1020bc (Jason mood (29) #2)
    0x1A1DD87F,  // menu 0x1020c0 (Jason mood (29) #3)
    0x1A65C308,  // menu 0x1020c4 (Jason mood (29) #4)
    0x1E52B99A,  // menu 0x1020c8 (Jason mood (29) #5)
    0x238010BC,  // menu 0x1020cc (Jason mood (29) #6)
    0x2854EE95,  // menu 0x1020d0 (Jason mood (29) #7)
    0x3758A3AF,  // menu 0x1020d4 (Jason mood (29) #8)
    0x3E551E35,  // menu 0x1020d8 (Jason mood (29) #9)
    0x45907B84,  // menu 0x1020dc (Jason mood (29) #10)
    0x681E59F7,  // menu 0x1020e0 (Jason mood (29) #11)
    0x69E5E8C7,  // menu 0x1020e4 (Jason mood (29) #12)
    0x6D7D1BBB,  // menu 0x1020e8 (Jason mood (29) #13)
    0x6EEA45E0,  // menu 0x1020ec (Jason mood (29) #14)
    0x6F9A39F1,  // menu 0x1020f0 (Jason mood (29) #15)
    0x71C48FC9,  // menu 0x1020f4 (Jason mood (29) #16)
    0x82BD63E0,  // menu 0x1020f8 (Jason mood (29) #17)
    0x94749BA0,  // menu 0x1020fc (Jason mood (29) #18)
    0x96878773,  // menu 0x102100 (Jason mood (29) #19)
    0x96DAAE35,  // menu 0x102104 (Jason mood (29) #20)
    0x9AC53A9E,  // menu 0x102108 (Jason mood (29) #21)
    0xA1759896,  // menu 0x10210c (Jason mood (29) #22)
    0xAFB2C30B,  // menu 0x102110 (Jason mood (29) #23)
    0xB12BB658,  // menu 0x102114 (Jason mood (29) #24)
    0xB4380A75,  // menu 0x102118 (Jason mood (29) #25)
    0xCBEE45DC,  // menu 0x10211c (Jason mood (29) #26)
    0xEC14551E,  // menu 0x102120 (Jason mood (29) #27)
    0xEFA6C738,  // menu 0x102124 (Jason mood (29) #28)
    0xF4A2EB17,  // menu 0x102128 (Jason mood (29) #29)
    0x1055153C,  // menu 0x10212c (Lucia layer (35) #1)
    0x1B6E52A1,  // menu 0x102130 (Lucia layer (35) #2)
    0x229D9B11,  // menu 0x102134 (Lucia layer (35) #3)
    0x35F2A248,  // menu 0x102138 (Lucia layer (35) #4)
    0x39D54235,  // menu 0x10213c (Lucia layer (35) #5)
    0x03D8F674,  // menu 0x102140 (Lucia layer (35) #6)
    0x426B489C,  // menu 0x102144 (Lucia layer (35) #7)
    0x43CB4F49,  // menu 0x102148 (Lucia layer (35) #8)
    0x46A94647,  // menu 0x10214c (Lucia layer (35) #9)
    0x5A7413C7,  // menu 0x102150 (Lucia layer (35) #10)
    0x7347505E,  // menu 0x102154 (Lucia layer (35) #11)
    0x76F22B3D,  // menu 0x102158 (Lucia layer (35) #12)
    0x7D73068F,  // menu 0x10215c (Lucia layer (35) #13)
    0x7F80056B,  // menu 0x102160 (Lucia layer (35) #14)
    0x7F99F796,  // menu 0x102164 (Lucia layer (35) #15)
    0x7FF36F2F,  // menu 0x102168 (Lucia layer (35) #16)
    0x080C9091,  // menu 0x10216c (Lucia layer (35) #17)
    0x0A45B403,  // menu 0x102170 (Lucia layer (35) #18)
    0xA4A4B0B6,  // menu 0x102174 (Lucia layer (35) #19)
    0x0A8FD9DE,  // menu 0x102178 (Lucia layer (35) #20)
    0xAA3095C4,  // menu 0x10217c (Lucia layer (35) #21)
    0x0B186695,  // menu 0x102180 (Lucia layer (35) #22)
    0xB1918E1F,  // menu 0x102184 (Lucia layer (35) #23)
    0xBB94D498,  // menu 0x102188 (Lucia layer (35) #24)
    0xBB9F981F,  // menu 0x10218c (Lucia layer (35) #25)
    0xC32637ED,  // menu 0x102190 (Lucia layer (35) #26)
    0xD5F50958,  // menu 0x102194 (Lucia layer (35) #27)
    0xD963BD2D,  // menu 0x102198 (Lucia layer (35) #28)
    0xDC720040,  // menu 0x10219c (Lucia layer (35) #29)
    0xDD0B5987,  // menu 0x1021a0 (Lucia layer (35) #30)
    0xDDAE1234,  // menu 0x1021a4 (Lucia layer (35) #31)
    0xF0545CAF,  // menu 0x1021a8 (Lucia layer (35) #32)
    0xF4847AA7,  // menu 0x1021ac (Lucia layer (35) #33)
    0xF60F791F,  // menu 0x1021b0 (Lucia layer (35) #34)
    0xF8A410C0,  // menu 0x1021b4 (Lucia layer (35) #35)
    0x18DCB1F4,  // menu 0x1021b8 (Lucia 1-shot (13) #1)
    0x2E8E6F64,  // menu 0x1021bc (Lucia 1-shot (13) #2)
    0x36645BD6,  // menu 0x1021c0 (Lucia 1-shot (13) #3)
    0x9AF64832,  // menu 0x1021c4 (Lucia 1-shot (13) #4)
    0xBFB911B7,  // menu 0x1021c8 (Lucia 1-shot (13) #5)
    0xC39593D8,  // menu 0x1021cc (Lucia 1-shot (13) #6)
    0xC45CF7CD,  // menu 0x1021d0 (Lucia 1-shot (13) #7)
    0xD120B486,  // menu 0x1021d4 (Lucia 1-shot (13) #8)
    0xE7974F52,  // menu 0x1021d8 (Lucia 1-shot (13) #9)
    0xF5AC7D9D,  // menu 0x1021dc (Lucia 1-shot (13) #10)
    0xF8D0FE4E,  // menu 0x1021e0 (Lucia 1-shot (13) #11)
    0xF90D723E,  // menu 0x1021e4 (Lucia 1-shot (13) #12)
    0xFA730196,  // menu 0x1021e8 (Lucia 1-shot (13) #13)
    0x1B8CA915,  // menu 0x1021ec (Jason 1-shot (12) #1)
    0x2921C43F,  // menu 0x1021f0 (Jason 1-shot (12) #2)
    0x36D55FAE,  // menu 0x1021f4 (Jason 1-shot (12) #3)
    0x56E37C74,  // menu 0x1021f8 (Jason 1-shot (12) #4)
    0x79A9916B,  // menu 0x1021fc (Jason 1-shot (12) #5)
    0x885FAED7,  // menu 0x102200 (Jason 1-shot (12) #6)
    0x92C87667,  // menu 0x102204 (Jason 1-shot (12) #7)
    0x952D4872,  // menu 0x102208 (Jason 1-shot (12) #8)
    0x9DC292E6,  // menu 0x10220c (Jason 1-shot (12) #9)
    0xD529F8FF,  // menu 0x102210 (Jason 1-shot (12) #10)
    0xE9C9A464,  // menu 0x102214 (Jason 1-shot (12) #11)
    0xF7F340B7,  // menu 0x102218 (Jason 1-shot (12) #12)
};

// The Animations page's Quick submenus, in menu order (menu records 0xc61b0 .. 0xc62b0).
inline constexpr const char* kQuickPages[] = {"Dances", "Strip club", "Sexy", "Gestures", "Fun"};

inline constexpr QuickAnim kQuickAnims[] = {
    {"Techno (male)", 0xFEDE5FB8, 0},  // menu 0xbda30
    {"Hip hop (male)", 0x2CEBB2A8, 0},  // menu 0xbda40
    {"Twerk", 0x2BAB5202, 2},  // menu 0xbda50
    {"Push-ups", 0x02957F12, 4},  // menu 0xbda60
    {"Sit-ups", 0x4FD35842, 4},  // menu 0xbda70
    {"Yoga", 0xBA6BA533, 4},  // menu 0xbda80
    {"Meditate", 0x5DA5BFAF, 4},  // menu 0xbda90
    {"Cheer", 0x87D32656, 3},  // menu 0xbdaa0
    {"Selfie", 0xC8C1F464, 4},  // menu 0xbdab0
    {"Drunk (vomit)", 0xEACD2B51, 4},  // menu 0xbdac0
    {"Techno (female)", 0x8675E147, 0},  // menu 0xbdad0
    {"Techno max (male)", 0x5689ABC2, 0},  // menu 0xbdae0
    {"Techno max (female)", 0x9730739C, 0},  // menu 0xbdaf0
    {"Hip hop (female)", 0x434DEDEE, 0},  // menu 0xbdb00
    {"Hip hop chill (male)", 0x2D1E34C3, 0},  // menu 0xbdb10
    {"Hip hop cringe", 0x5F0CA9B2, 0},  // menu 0xbdb20
    {"Latin (female)", 0xC5AB6F52, 0},  // menu 0xbdb30
    {"Latin (male)", 0x3B963227, 0},  // menu 0xbdb40
    {"Rock (male)", 0x5C8E85A1, 0},  // menu 0xbdb50
    {"Rock (female)", 0x494AA8DF, 0},  // menu 0xbdb60
    {"Rock max (male)", 0xAD267991, 0},  // menu 0xbdb70
    {"Rock + drink", 0x1105E3FA, 0},  // menu 0xbdb80
    {"Drunk dance", 0xECC06FB9, 0},  // menu 0xbdb90
    {"Railing techno", 0x0D9C4E41, 0},  // menu 0xbdba0
    {"Pole dance (front)", 0x1AF750EA, 1},  // menu 0xbdbb0
    {"Pole dance (back)", 0x9E467F4B, 1},  // menu 0xbdbc0
    {"Pole look (loop)", 0x414E899B, 1},  // menu 0xbdbd0
    {"Pole idle (low)", 0xCA116C73, 1},  // menu 0xbdbe0
    {"Pole idle (med)", 0x557F5607, 1},  // menu 0xbdbf0
    {"Pole enter", 0xF2335CFA, 1},  // menu 0xbdc00
    {"Stripper idle 1", 0xE2A2BEC7, 1},  // menu 0xbdc10
    {"Stripper idle 2", 0x52F24601, 1},  // menu 0xbdc20
    {"Stripper walk", 0xBD687306, 1},  // menu 0xbdc30
    {"Club dance (Jason)", 0x554619EF, 1},  // menu 0xbdc40
    {"Club head bob (Jason)", 0xBB1E00AD, 1},  // menu 0xbdc50
    {"Club paired (Jason)", 0xE4E2A902, 1},  // menu 0xbdc60
    {"Twerk 2", 0x6E5A327A, 2},  // menu 0xbdc70
    {"Twerk (stage)", 0xAB3118E5, 2},  // menu 0xbdc80
    {"Twerk (booth)", 0xCDD5D05C, 2},  // menu 0xbdc90
    {"Twerk (railing)", 0x73E909B8, 2},  // menu 0xbdca0
    {"Sexy hip hop", 0xA59FBB61, 2},  // menu 0xbdcb0
    {"Sexy hip hop max", 0x658F3F20, 2},  // menu 0xbdcc0
    {"Sexy latin", 0xC3F29F4F, 2},  // menu 0xbdcd0
    {"Sexy latin, hands up", 0x07C99EA8, 2},  // menu 0xbdce0
    {"Sexy rock max", 0x0B9241C7, 2},  // menu 0xbdcf0
    {"Sexy techno max", 0xA0CD3626, 2},  // menu 0xbdd00
    {"Sexy techno", 0x39B81EAD, 2},  // menu 0xbdd10
    {"Dancer waiting A", 0x3B33B1BF, 2},  // menu 0xbdd20
    {"Dancer waiting B", 0x82CDB9ED, 2},  // menu 0xbdd30
    {"Dancer waiting C", 0x71B424E3, 2},  // menu 0xbdd40
    {"Sexy (railing)", 0x839252CE, 2},  // menu 0xbdd50
    {"Talk (male)", 0xF7A1380E, 3},  // menu 0xbdd60
    {"Talk (female)", 0xE29025E8, 3},  // menu 0xbdd70
    {"Angry (male)", 0x68A40019, 3},  // menu 0xbdd80
    {"Angry (female)", 0x68A04AE2, 3},  // menu 0xbdd90
    {"Annoyed", 0x3AF55C24, 3},  // menu 0xbdda0
    {"Shocked", 0x1B8737C5, 3},  // menu 0xbddb0
    {"Karen shouting", 0xAB906998, 3},  // menu 0xbddc0
    {"Cheer (female)", 0x101FE1C1, 3},  // menu 0xbddd0
    {"Smoke (railing)", 0x18ECC0C3, 4},  // menu 0xbdde0
    {"Drunk smoke (railing)", 0x86361461, 4},  // menu 0xbddf0
    {"Sunbathe", 0xFD645E54, 4},  // menu 0xbde00
    {"Cower", 0x023C2361, 4},  // menu 0xbde10
    {"Music, upbeat", 0xECF929B6, 4},  // menu 0xbde20
    {"Sleep (Jason)", 0x2A603263, 4},  // menu 0xbde30
    {"Sleep (Lucia)", 0x80300076, 4},  // menu 0xbde40
    {"Selfie (kneel)", 0x957015EE, 4},  // menu 0xbde50
};

inline constexpr PairedAnim kPairedAnims[] = {
    {"Fist bump", 0xBE04BB44, 0xDA538ED9},  // menu 0xbd4a0
    {"Hug", 0x9C795877, 0xCEA37259},  // menu 0xbd4b0
    {"Supportive hug", 0xA623A10A, 0xBD613032},  // menu 0xbd4c0
    {"Hold close", 0xE6A70EF0, 0x693034AB},  // menu 0xbd4d0
    {"Kiss", 0x4BCE02BF, 0xF2690E24},  // menu 0xbd4e0
    {"Passionate kiss", 0x1C7DE8BB, 0xC577A417},  // menu 0xbd4f0
    {"Cheers (drink)", 0x3747F6A8, 0xF5457AB2},  // menu 0xbd500
    {"Celebrate", 0xE5357FCD, 0xA89981E6},  // menu 0xbd510
    {"Dance together", 0xDDF6F5C7, 0xAC836197},  // menu 0xbd520
    {"Playful", 0x3ED92A89, 0x2D560A19},  // menu 0xbd530
};

}  // namespace leonida::features::animation_table
