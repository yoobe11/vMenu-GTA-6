// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "model.h"

using namespace leonida;

namespace {
struct Fixture {
  Menu m;
  int root = m.AddPage("Leonida");
  int sub = m.AddPage("Self Menu");
  std::vector<Change> changes;
  Fixture() {
    m.AddSubmenu(root, "Self Menu", sub);
    m.AddAction(root, "Quit", 7);
    m.AddToggle(sub, "God mode", false, 1);
    m.AddSlider(sub, "Health (%)", 50, 0, 100, 25, 2);
    m.AddList(sub, "Weather", {"Clear", "Rain", "Fog"}, 0, 3);
    m.SetOnChange([this](const Change& c) { changes.push_back(c); });
  }
};
}  // namespace

TEST(MenuModel, MoveWrapsBothWays) {
  Fixture f;
  EXPECT_EQ(f.m.Cursor(), 0u);
  f.m.Move(-1);
  EXPECT_EQ(f.m.Cursor(), 1u);  // wrapped to the last row
  f.m.Move(1);
  EXPECT_EQ(f.m.Cursor(), 0u);  // and back to the first
  f.m.Move(5);
  EXPECT_EQ(f.m.Cursor(), 1u);  // 5 mod 2 rows
}

TEST(MenuModel, ToggleFlipsAndReportsTheChange) {
  Fixture f;
  f.m.Activate();  // enter Self Menu
  ASSERT_EQ(f.m.CurrentPage(), f.sub);
  f.m.Activate();  // God mode
  ASSERT_EQ(f.changes.size(), 1u);
  EXPECT_EQ(f.changes[0].kind, ItemKind::Toggle);
  EXPECT_TRUE(f.changes[0].on);
  EXPECT_EQ(f.changes[0].id, 1);
  EXPECT_EQ(f.changes[0].page, f.sub);
  f.m.Adjust(-1);  // Left flips too
  ASSERT_EQ(f.changes.size(), 2u);
  EXPECT_FALSE(f.changes[1].on);
  EXPECT_FALSE(f.m.Current().items[0].on);
}

TEST(MenuModel, SliderClampsAndReportsOnlyRealChanges) {
  Fixture f;
  f.m.Activate();
  f.m.Move(1);  // Health slider at 50
  f.m.Adjust(1);
  f.m.Adjust(1);
  f.m.Adjust(1);  // 75, 100, then clamped
  ASSERT_EQ(f.changes.size(), 2u);
  EXPECT_DOUBLE_EQ(f.changes[1].value, 100);
  EXPECT_DOUBLE_EQ(f.m.Current().items[1].value, 100);
  for (int i = 0; i < 6; ++i) f.m.Adjust(-1);
  EXPECT_DOUBLE_EQ(f.m.Current().items[1].value, 0);
  EXPECT_EQ(f.changes.size(), 6u);  // 2 up + 4 down to 0, the rest clamped silently
}

TEST(MenuModel, ListWrapsAndSetValuesAreSilent) {
  Fixture f;
  f.m.Activate();
  f.m.Move(2);  // Weather
  f.m.Adjust(-1);
  EXPECT_EQ(f.m.Current().items[2].index, 2u);  // wrapped to the last option
  f.m.Adjust(1);
  EXPECT_EQ(f.m.Current().items[2].index, 0u);
  const size_t n = f.changes.size();
  EXPECT_TRUE(f.m.SetList(f.sub, 2, 1));
  EXPECT_TRUE(f.m.SetToggle(f.sub, 0, true));
  EXPECT_TRUE(f.m.SetSlider(f.sub, 1, 500));  // clamped
  EXPECT_DOUBLE_EQ(f.m.GetPage(f.sub).items[1].value, 100);
  EXPECT_FALSE(f.m.SetToggle(f.sub, 1, true));  // wrong kind
  EXPECT_FALSE(f.m.SetList(f.sub, 9, 0));       // bad index
  EXPECT_EQ(f.changes.size(), n);
}

TEST(MenuModel, BackLeavesASubmenuAndKeepsTheCursor) {
  Fixture f;
  f.m.Activate();
  EXPECT_EQ(f.m.Depth(), 1u);
  f.m.Move(2);
  EXPECT_TRUE(f.m.Back());
  EXPECT_EQ(f.m.CurrentPage(), f.root);
  EXPECT_EQ(f.m.Depth(), 0u);
  f.m.Activate();  // re-enter: the page remembered its cursor
  EXPECT_EQ(f.m.Cursor(), 2u);
}

TEST(MenuModel, BackAtRootIsANoOp) {
  Fixture f;
  f.m.Move(1);
  EXPECT_FALSE(f.m.Back());
  EXPECT_EQ(f.m.CurrentPage(), f.root);
  EXPECT_EQ(f.m.Cursor(), 1u);
}

TEST(MenuModel, ActionFiresItsId) {
  Fixture f;
  f.m.Move(1);
  f.m.Activate();
  ASSERT_EQ(f.changes.size(), 1u);
  EXPECT_EQ(f.changes[0].kind, ItemKind::Action);
  EXPECT_EQ(f.changes[0].id, 7);
}

TEST(MenuModel, EmptyPageIsSafe) {
  Menu m;
  const int root = m.AddPage("Leonida");
  const int empty = m.AddPage("Fun Menu");
  m.AddSubmenu(root, "Fun Menu", empty);
  m.Activate();
  ASSERT_EQ(m.CurrentPage(), empty);
  m.Move(1);
  m.Move(-1);
  m.Adjust(1);
  m.Activate();
  EXPECT_EQ(m.CursorItem(), nullptr);
  EXPECT_EQ(m.Visible(16).count, 0u);
  EXPECT_TRUE(m.Back());
  Menu none;  // no pages at all
  none.Move(1);
  none.Activate();
  EXPECT_FALSE(none.Back());
}

TEST(MenuModel, LongPageScrollsWithTheCursor) {
  Menu m;
  const int root = m.AddPage("Leonida");
  for (int i = 0; i < 40; ++i) m.AddAction(root, "Row " + std::to_string(i));
  Window w = m.Visible(16);
  EXPECT_EQ(w.first, 0u);
  EXPECT_EQ(w.count, 16u);
  for (int i = 0; i < 15; ++i) m.Move(1);
  EXPECT_EQ(m.Visible(16).first, 0u);  // cursor on the last visible row: no scroll yet
  m.Move(1);
  w = m.Visible(16);
  EXPECT_EQ(w.first, 1u);  // scrolls by one
  m.Move(-1);
  EXPECT_EQ(m.Visible(16).first, 1u);  // still inside the window
  m.Move(-15);
  EXPECT_EQ(m.Visible(16).first, 0u);  // scrolled back up with the cursor (row 0)
  m.Move(-1);                          // wrap to the last row
  w = m.Visible(16);
  EXPECT_EQ(m.Cursor(), 39u);
  EXPECT_EQ(w.first, 24u);
  EXPECT_EQ(w.count, 16u);
  m.Move(1);  // wrap to the first
  EXPECT_EQ(m.Visible(16).first, 0u);
}

TEST(MenuModel, RevisionChangesWithWhatIsDrawn) {
  Fixture f;
  const uint64_t r = f.m.revision();
  f.m.Move(1);
  EXPECT_NE(f.m.revision(), r);
}

TEST(MenuModel, PlaceholderTreeHasLeonidasTopLevelMenus) {
  Menu m = BuildPlaceholderMenu();
  EXPECT_EQ(m.GetPage(0).title, "Leonida");
  const auto& items = m.GetPage(0).items;
  // Leonida v0.6's root page, in its order (Task 2's menu tree).
  std::vector<std::string> labels;
  for (const Item& it : items) labels.push_back(it.label);
  EXPECT_EQ(labels, (std::vector<std::string>{
                        "Self Menu", "Player Model Menu", "Stats Menu", "Wanted Level Menu", "Vehicle Menu",
                        "Teleport Menu", "Weapon Menu", "World Menu", "Consumables Menu", "Object Spooner Menu",
                        "Bodyguard Menu", "Animations Menu", "Fun Menu", "Particles Menu", "Game Mods Menu",
                        "XML Community Menu", "IPL Menu", "Misc Menu", "Settings Menu", "Debug Menu"}));
  for (const Item& it : items) {
    EXPECT_EQ(it.kind, ItemKind::Submenu);
    EXPECT_TRUE(m.GetPage(it.target).items.empty());
    EXPECT_EQ(m.GetPage(it.target).title, it.label);
  }
}

TEST(MenuModel, AnEmptyMenuDoesNotThrow) {
  Menu m;
  EXPECT_NO_THROW(m.Current());
  EXPECT_TRUE(m.Current().items.empty());
  EXPECT_EQ(m.Cursor(), 0u);
  EXPECT_NO_THROW(m.GetPage(3));
  EXPECT_TRUE(m.GetPage(-1).items.empty());
  EXPECT_EQ(m.CursorItem(), nullptr);
}

TEST(MenuModel, ADisabledRowNeitherChangesNorReports) {
  Fixture f;
  ASSERT_TRUE(f.m.SetDisabled(f.sub, 0, true));  // God mode
  EXPECT_FALSE(f.m.SetDisabled(f.sub, 9, true));
  f.m.Activate();  // enter Self Menu
  f.m.Activate();
  f.m.Adjust(1);
  f.m.Adjust(-1);
  EXPECT_TRUE(f.changes.empty());
  EXPECT_FALSE(f.m.Current().items[0].on);
  EXPECT_TRUE(f.m.Current().items[0].disabled);
  f.m.Move(1);  // the cursor still moves over it
  EXPECT_EQ(f.m.Cursor(), 1u);
}

// Task 8c: a status row (Leonida's "info" rows, e.g. Vehicle Menu > In this slot) shows a text read
// when drawn; selecting or adjusting it changes nothing and reports nothing.
TEST(MenuModel, AnInfoRowShowsItsTextAndNeverReports) {
  Fixture f;
  std::string text = "Empty";
  const size_t i = f.m.AddInfo(f.root, "In this slot", [&text] { return text; }, 9);
  ASSERT_EQ(i, 2u);
  const Item& it = f.m.GetPage(f.root).items[i];
  EXPECT_EQ(it.kind, ItemKind::Info);
  EXPECT_EQ(it.id, 9);
  ASSERT_TRUE(bool(it.text));
  EXPECT_EQ(it.text(), "Empty");
  text = "model 0x1234ABCD";
  EXPECT_EQ(it.text(), "model 0x1234ABCD");
  f.m.Move(2);
  ASSERT_EQ(f.m.Cursor(), 2u);
  f.m.Activate();
  f.m.Adjust(1);
  f.m.Adjust(-1);
  EXPECT_TRUE(f.changes.empty());
  EXPECT_EQ(f.m.Depth(), 0u);
  EXPECT_EQ(f.m.AddInfo(99, "x", {}), SIZE_MAX);
}

// Task 8f1 fix 1: Leonida's lists whose Cross runs an action (CONFIG.md: "Set wanted stars, Add cash,
// Door, Trick..."): Left / Right only pick the action's argument; Cross runs it with the current value.
TEST(MenuModel, ACrossActionListScrollsSilentlyAndCrossFiresTheCurrentValue) {
  Fixture f;
  const size_t stars = f.m.AddList(f.sub, "Set wanted stars", {"0", "1", "2", "3"}, 0, 9);
  ASSERT_TRUE(f.m.SetFiresOnActivate(f.sub, stars, true));
  EXPECT_FALSE(f.m.SetFiresOnActivate(f.sub, 99, true));
  EXPECT_FALSE(f.m.SetFiresOnActivate(f.sub, 0, true));  // a toggle: wrong kind
  f.m.Activate();  // enter Self Menu
  f.m.Move(int(stars));
  const uint64_t rev = f.m.revision();
  f.m.Adjust(1);
  f.m.Adjust(1);
  f.m.Adjust(1);
  EXPECT_TRUE(f.changes.empty());  // scrolling fires nothing
  EXPECT_EQ(f.m.Current().items[stars].index, 3u);
  EXPECT_NE(f.m.revision(), rev);  // but the shown value moved
  f.m.Activate();
  ASSERT_EQ(f.changes.size(), 1u);
  EXPECT_EQ(f.changes[0].id, 9);
  EXPECT_EQ(f.changes[0].kind, ItemKind::List);
  EXPECT_EQ(f.changes[0].index, 3u);
  EXPECT_EQ(f.m.Current().items[stars].index, 3u);  // Cross does not step
  f.m.Activate();  // the same value again
  ASSERT_EQ(f.changes.size(), 2u);
  EXPECT_EQ(f.changes[1].index, 3u);
  f.m.Adjust(-1);
  EXPECT_EQ(f.changes.size(), 2u);
  EXPECT_EQ(f.m.Current().items[stars].index, 2u);
}

TEST(MenuModel, ANormalListStillFiresOnEveryStepAndCrossSteps) {
  Fixture f;
  f.m.Activate();
  f.m.Move(2);  // Weather
  f.m.Adjust(1);
  ASSERT_EQ(f.changes.size(), 1u);
  EXPECT_EQ(f.changes[0].index, 1u);
  f.m.Activate();  // Cross steps a value list
  ASSERT_EQ(f.changes.size(), 2u);
  EXPECT_EQ(f.changes[1].index, 2u);
  EXPECT_FALSE(f.m.Current().items[2].fires_on_activate);
}

TEST(MenuModel, ADisabledCrossActionListDoesNothing) {
  Fixture f;
  const size_t door = f.m.AddList(f.sub, "Door", {"Open", "Shut"}, 0, 8);
  f.m.SetFiresOnActivate(f.sub, door, true);
  f.m.SetDisabled(f.sub, door, true);
  f.m.Activate();
  f.m.Move(int(door));
  f.m.Adjust(1);
  f.m.Activate();
  EXPECT_TRUE(f.changes.empty());
  EXPECT_EQ(f.m.Current().items[door].index, 0u);
}

// Task 8f2 fix 1: two rows on one Leonida variable (Slow motion in the Self and Fun menus) are linked:
// a change on one shows on the other (silently: only the changed row reports).
TEST(MenuModel, LinkedItemsShowOneValue) {
  Fixture f;
  const int other = f.m.AddPage("Fun Menu");
  f.m.AddSubmenu(f.root, "Fun Menu", other);
  const size_t a = f.m.AddList(other, "Weather", {"Clear", "Rain", "Fog"}, 0, 4);
  EXPECT_FALSE(f.m.SetLink(other, 9, 1));  // bad index
  ASSERT_TRUE(f.m.SetLink(f.sub, 2, 1));
  ASSERT_TRUE(f.m.SetLink(other, a, 1));
  f.m.Activate();  // Self Menu
  f.m.Move(2);     // its Weather
  f.m.Adjust(1);
  ASSERT_EQ(f.changes.size(), 1u);
  EXPECT_EQ(f.changes[0].id, 3);
  EXPECT_EQ(f.m.GetPage(other).items[a].index, 1u);
  f.m.Adjust(-1);
  EXPECT_EQ(f.m.GetPage(other).items[a].index, 0u);
  EXPECT_EQ(f.changes.size(), 2u);
  EXPECT_EQ(f.m.GetPage(f.sub).items[0].on, false);  // unlinked rows untouched
}

// Task 9a: loading config.json finds a row's item by its id and sets it silently; a set value shows on the
// linked items too (one Leonida variable, one value).
TEST(MenuModel, LocateFindsAnItemByIdAndSetValuesReachLinkedItems) {
  Fixture f;
  const int other = f.m.AddPage("Fun Menu");
  f.m.AddSubmenu(f.root, "Fun Menu", other);
  const size_t a = f.m.AddList(other, "Weather", {"Clear", "Rain", "Fog"}, 0, 4);
  ASSERT_TRUE(f.m.SetLink(f.sub, 2, 1));
  ASSERT_TRUE(f.m.SetLink(other, a, 1));
  ASSERT_TRUE(f.m.Locate(3));
  EXPECT_EQ(*f.m.Locate(3), (std::pair<int, size_t>{f.sub, 2}));
  EXPECT_EQ(*f.m.Locate(4), (std::pair<int, size_t>{other, a}));
  EXPECT_EQ(*f.m.Locate(7), (std::pair<int, size_t>{f.root, 1}));
  EXPECT_FALSE(f.m.Locate(0));   // submenu rows carry no id
  EXPECT_FALSE(f.m.Locate(99));
  EXPECT_TRUE(f.m.SetList(f.sub, 2, 2));
  EXPECT_EQ(f.m.GetPage(other).items[a].index, 2u);
  EXPECT_TRUE(f.changes.empty());
}

// Task 9b: pages built at run time (the XML file pages): a page's rows are replaced as a whole, its title can
// change, and a row can be turned into an entry onto such a page.
TEST(MenuModel, SetItemsReplacesAPagesRowsAndKeepsTheCursorInside) {
  Fixture f;
  f.m.Activate();  // into Self Menu
  f.m.Move(2);     // its third row
  const uint64_t before = f.m.revision();
  Item a;
  a.label = "Only row";
  a.id = 50;
  ASSERT_TRUE(f.m.SetItems(f.sub, {a}));
  EXPECT_GT(f.m.revision(), before);
  ASSERT_EQ(f.m.Current().items.size(), 1u);
  EXPECT_EQ(f.m.Cursor(), 0u);  // clamped to the last row
  f.m.Activate();
  ASSERT_EQ(f.changes.size(), 1u);
  EXPECT_EQ(f.changes[0].id, 50);
  ASSERT_TRUE(f.m.SetItems(f.sub, {}));
  EXPECT_EQ(f.m.CursorItem(), nullptr);
  f.m.Activate();  // an empty page: nothing happens
  EXPECT_EQ(f.changes.size(), 1u);
  EXPECT_FALSE(f.m.SetItems(99, {a}));
  EXPECT_TRUE(f.m.SetTitle(f.sub, "Saved locations"));
  EXPECT_EQ(f.m.GetPage(f.sub).title, "Saved locations");
  EXPECT_FALSE(f.m.SetTitle(99, "x"));
}

TEST(MenuModel, PointSubmenuTurnsARowIntoAnEnabledEntryOntoAPage) {
  Fixture f;
  const int files = f.m.AddPage("Teleport Menu");
  ASSERT_TRUE(f.m.SetDisabled(f.root, 1, true));  // "Quit", say a placeholder
  ASSERT_TRUE(f.m.PointSubmenu(f.root, 1, files, "Saved locations"));
  const Item& it = f.m.GetPage(f.root).items[1];
  EXPECT_EQ(it.kind, ItemKind::Submenu);
  EXPECT_EQ(it.target, files);
  EXPECT_EQ(it.label, "Saved locations");
  EXPECT_FALSE(it.disabled);
  f.m.Move(1);
  f.m.Activate();
  EXPECT_EQ(f.m.CurrentPage(), files);
  EXPECT_TRUE(f.changes.empty());  // entering a page reports nothing
  EXPECT_FALSE(f.m.PointSubmenu(f.root, 9, files, "x"));
  EXPECT_FALSE(f.m.PointSubmenu(f.root, 0, 99, "x"));  // no such page
}
