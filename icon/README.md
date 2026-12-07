# Your app icon

Put your own icon here, and every build uses it instead of the placeholder.

## Steps

1. Make a **square PNG**, ideally **1024 × 1024 pixels** (a transparent background or rounded corners look best on
   macOS).
2. Name it **`icon.png`** and save it in this folder:
   ```
   icon/
   ├── README.md   (this file)
   └── icon.png    ← your image
   ```
3. Rebuild: `./build.sh` (macOS) or `./build_sdl.sh windows SDL2-2.30.9` (Windows). The build makes the icon files from
   your PNG: on macOS with the built-in `sips` and `iconutil`, for Windows with Pillow (`pip install pillow`) or
   ImageMagick. The Linux build has no app icon of its own.
4. On macOS, if the old icon still shows, drag the old app to the Trash and open the new one (macOS caches icons).

## Other options

- Already have icon files? Put **`AppIcon.icns`** (macOS) and/or **`multivania.ico`** (Windows) here instead. They
  take priority over `icon.png`.
- For an icon only your own builds use, put the files in **`mac/local/`** instead. Git ignores that folder, so they're
  never uploaded.
- Which icon a build uses, first match wins:
  1. `mac/local/AppIcon.icns` / `mac/local/multivania.ico` (private, never uploaded)
  2. `icon/AppIcon.icns` / `icon/multivania.ico`
  3. `icon/icon.png` (converted during the build)
  4. `mac/icon/` (the placeholder, drawn by `tools/mkicon.py`)

Anything in this folder is uploaded with the project, so only use artwork you made yourself or have the right to
share (not the game's box art, logo or sprites).
