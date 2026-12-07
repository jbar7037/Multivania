# Your app icon

Put your own icon here and every build uses it instead of the default (`mac/icon/`):

- **`icon.png`**: a square PNG, ideally 1024 × 1024 pixels with a transparent or rounded background.
  That's all you need. The build makes the macOS and Windows icon files from it.
- Or, if you've already made them yourself: **`AppIcon.icns`** (macOS) and/or **`multivania.ico`** (Windows).
  These win over `icon.png`.

Then rebuild (`./build.sh`, or `./build_sdl.sh windows ...`).

This folder is part of the repository, so an icon you put here is shared with everyone who clones it.
Only use artwork you made yourself or have the right to share (not the game's box art, logo or sprites).
For an icon that's only for your own builds, use `mac/local/` instead: git ignores it.

Which icon a build uses, first match wins:

1. `mac/local/AppIcon.icns` / `mac/local/multivania.ico` (private, never committed)
2. `icon/AppIcon.icns` / `icon/multivania.ico`
3. `icon/icon.png` (converted during the build)
4. `mac/icon/` (the default icon, made by `tools/mkicon.py`)
