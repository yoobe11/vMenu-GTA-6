# Yoobe Menu: rename and live theme (design)

Date: 2026-12-11. Branch `feat/yoobe-look` (worktree `leonida-pc-yoobe`), from 9fe04c0. On the user's instruction,
feat/menu-look was fast-forwarded into feat/leonida-pc-port first. This design builds on `2026-12-10-menu-look-design.md`.
The user's brief is the requirement; this file records their decisions and ours.

## User decisions (2026-12-11)
- Base: merge menu-look first (done, as a fast-forward), then branch `feat/yoobe-look`.
- Files and folders: **rename, with migration**.
- The C++ namespace `leonida::` and the file names under `src/`: **keep**.
- Before building every mood: show the palette and one preview image, and wait for the user's sign-off.

## Part 1: rename

**Shown name: "Yoobe Menu"** everywhere the player sees the menu's name:
- the root page title (the `Theme::title` default);
- the README;
- log lines that name the menu;
- the release zips, `yoobe-menu-<version>.zip` and `yoobe-menu-<version>-src.zip`.

The README says: "Yoobe Menu, a PC port of the Leonida v0.6 mod menu by AlexZero / goodfeelings". CREDITS.md, LICENSE
and the credit line stay. Feature labels and config.json keys do not change.

**File names:**
- `mods\leonida.dll` becomes `mods\yoobe.dll`;
- `mods\leonida\` becomes `mods\yoobe\`;
- `mods\leonida\leonida-core.dll` becomes `mods\yoobe\yoobe-core.dll`;
- `%TEMP%\leonida-live\` becomes `%TEMP%\yoobe-live\`.

`settings.txt`, `config\config.json`, `lang\` and `xml\` keep their names inside the new folder.

**Migration** (in the loader, at start, before the core runs):
- When `mods\leonida\` exists, copy across each of `settings.txt`, `config\`, `lang\` and `xml\` that is missing from
  `mods\yoobe\`.
- Never overwrite a file that already exists in `mods\yoobe\`.
- Log each copy, and the total.
- Never delete or move the old folder: the user removes it.
- A pure, testable plan function decides what to copy; a thin Windows part does the copying.

**Two loaders.** darner loads every DLL in `mods\`, so an old `leonida.dll` left there would load too.
- The new loader takes both the old mutex name (`Local\leonida-loader-<pid>`) and its own.
- If the old mutex is already held, the old loader is running. The new one stays idle and logs that `mods\leonida.dll`
  must be removed.
- If the new loader wins, the old one finds its mutex taken and stays idle, as it already does for a second copy.
- Either way, exactly one menu runs.

**Install and package:** `tools/install-dev.cmd` and `tools/package-release.cmd` use the new names. Installing still
happens only when asked.

## Part 2: the Yoobe look (static default)
- **Header band:** a pink-to-orange gradient, around #FF4F8B to #FF9A3D, tuned so the white title passes 4.5:1
  contrast.
- **Panel:** deep plum / navy.
- **Selected row:** a sunset-gradient pill. Toggles and slider fills use the same accent.
- Everything from menu-look stays:
  - geometry;
  - fonts (rows 17 px, description 15 px at 1080p);
  - the label/value split;
  - the description box, scrollbar and breadcrumbs;
  - motion timing.
- The theme keys still override: a user colour wins over the live theme for that one part.

## Part 3: the live theme

**Snapshot.** Taken on the script thread about 4 times a second, and only while the menu is shown, so a closed overlay
costs nothing. The overlay never calls a native; it reads a small thread-safe snapshot.

- **Weather:** `0x09D5557CAEFDE2C9`, Worldsmith's weather read on this build (toggles.rs:321). It gives the weather name
  hash. NativeDB and Worldsmith disagree on its name (prev vs next, docs/leonida-features.md:1195), so it is used only
  as "the weather the game is in or heading to", and that is disclosed.
- **Rain amount:** `GET_RAIN_LEVEL`, 0x3ECFDDB46CE4A0B3. A float, and both sources agree on it. It is used for
  intensity and for the change between two weathers.
- **Clock:** `GET_CLOCK_HOURS` (already used).
- **Wanted:** `GET_PLAYER_WANTED_LEVEL` (already used).
- **Health:** `GET_ENTITY_HEALTH` / `GET_PED_MAX_HEALTH` on the player ped (already used).
- **In a vehicle:** `IS_PED_IN_ANY_VEHICLE`. Wrap it following the hashes.h rules if it isn't already.

**Weather classes**, from Leonida's 14 weather hashes (src/features/world.h, kLeonidaWeathers), plus Worldsmith's
thunderstorm read-back 0xfa4d667f:
- **storm:** Thunder, Thunderstorm, Hurricane, Sandstorm, and 0xfa4d667f;
- **rain:** Drizzle, Shower, Rain;
- **fog:** Misty, Fog;
- **clouds:** Clouds, Overcast, Dark overcast;
- **sunny:** Sunny, Clear.

An unknown hash falls back on the rain level: above 0.5 is storm-like rain, above 0.05 is rain, and anything lower is
sunny.

**Mood priority:** wanted > low health (< 30%) > storm > rain / fog / clouds > night (21:00 to 05:00) > sunny.
Moods blend over about 1.5 s. Only the lightning flash itself is instant.

**Effects** stay behind the content or on the border, never on the text. Text and the highlight keep full contrast in
every mood.
- **Storm:**
  - a darker panel;
  - lightning every 4 to 12 s (seeded scheduler), a short double flicker that brightens only the panel background;
  - thin diagonal rain streaks behind the rows, at low opacity.
- **Rain / fog / clouds:** a cooler, desaturated sunset, with drizzle for rain and a soft haze for fog.
- **Night:** a darker panel, with the accent shifted to neon pink and cyan and a subtle glow on the selected row.
- **Wanted:** red and blue light sweeping around the border. More stars make it faster and brighter. It fades out when
  the stars clear.
- **Low health:** a slow red border pulse, about 1 per second, faster below 15%.

**Performance:** at most about 2 ms per frame at 1080p, and nothing allocated per frame.

## Part 4: settings (Settings Menu), saved to config.json
- **Menu theme:** Live (default) / Sunset (fixed) / Classic (the menu-look blue).
- **Theme effects:** Full / Subtle / Off. Off keeps the mood colours but has no motion.
- **Flashing effects:** a toggle, off by default. While it is off, lightning is a gentle brighten with no flicker, and
  the police lights fade slowly with no flash.

## Part 5: tests, previews, docs
- **Tests:**
  - mood choice, including the priority order;
  - blend timing;
  - the seeded lightning scheduler;
  - effects never touching text pixels;
  - every pixel staying premultiplied;
  - contrast in every mood;
  - settings load and save;
  - the migration plan.
- **Previews:** `MenuRender.SampleMenuPreview` writes one PNG per mood when `LEONIDA_MENU_PREVIEW` is set: sunny, storm,
  rain, fog, night, wanted 1★, wanted 5★, low health.
- **Docs:** the in-game checks for each mood (pending), and the README (name, install paths, settings).
- **Build and package:** never install.

## Order and gates
1. The rename and migration, plus the static Yoobe look with one sunny preview. **Then stop for the user's sign-off.**
2. The snapshot, moods, effects and settings, then the previews per mood, the docs, the package and the report.
