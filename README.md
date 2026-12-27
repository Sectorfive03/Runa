# Runa

Runa is an open source media player for Windows, built with Qt 6 and QML. It
plays video and audio through libvlc, with a Kirigami interface and native
Windows integration.

Runa grew out of Haruna and keeps its interface and features, but the playback
engine was replaced with libvlc and the application targets Windows only.

Website: [runa.sectorfive.win](https://runa.sectorfive.win)

## Screenshots

| Buffaloed (2019) | Iron Sky (2012) | Gattaca (1997) |
| --- | --- | --- |
| ![Buffaloed](screenshots/buffaloed.png) | ![Iron Sky](screenshots/ironsky.png) | ![Gattaca](screenshots/gattaca.png) |

## Features

- **Hardware accelerated playback** - libvlc uses Direct3D 11 (D3D11VA) by
  default on Windows, with DXVA2 and software decoding as alternatives. See
  *Settings > Playback* to pick a decoder.
- **Native Windows integration**
  - Taskbar progress bar and previous / play-pause / next thumbnail buttons.
  - Single instance: files opened from Explorer or the command line are handed
    to the running window, which is brought to the front.
  - The display stays awake while a video is playing.
  - Own taskbar identity (AppUserModelID `win.sectorfive.runaplayer`).
- **Discord Rich Presence** - show the title, artist or album, poster or album
  art and watched progress on your Discord profile. See below.
- **Online metadata lookup** - for movies and series, the year, IMDb rating,
  genres, poster and IMDb link are filled in from IMDb and Cinemeta when the
  file name or tags do not have them. For songs, artist, album and cover art
  are filled in from Deezer. This is what powers the Discord status when a file
  has no tags or artwork of its own.
- Playlists, watch later, chapters, subtitles, audio/video track selection,
  YouTube playback via yt-dlp, screenshots and more.

## Discord Rich Presence

Discord Rich Presence is configured in **Settings > Discord**.

1. Create an application on the
   [Discord Developer Portal](https://discord.com/developers/applications).
2. Open *General Information* and copy the **Application ID**.
3. In Runa open **Settings > Discord**, tick **Enable Discord Rich Presence**
   and paste the ID into **Application ID**. Discord has to be running; the
   status indicator shows when Runa is connected.
4. Optional: under *Rich Presence > Art Assets* upload images named `runa`
   (large image fallback), `play` and `pause` (small images). When an IMDb
   poster or Deezer album cover was found online, that image is used instead
   of `runa`.

The page also has a live preview of the current activity and switches for
artwork, watched progress, keeping the status while paused, the "Runa Player"
link button and the IMDb / Deezer link button.

### What is shown

- **Movies and series**: `Title (Year)` as the main line; the second line
  shows `IMDb 8.8 • Genre1, Genre2` when found online, or `Watching` /
  `Paused` otherwise. The large image is the IMDb poster, the elapsed and
  remaining time is shown while playing and the link button opens the IMDb
  page.
- **Music**: the song title and `Artist • Album` when local tags or the online
  lookup provide them; the large image is the Deezer album cover when found.
  The link button opens the song on Deezer (or Runa's button can be shown).
- **YouTube**: the video title and thumbnail.

### Online metadata

The lookup is done by Runa itself and needs no accounts or API keys. Only the
file name or embedded tags (title, artist, album) are sent; the file itself
never leaves the machine. It can be turned off with *Look up missing movie &
music info online* in **Settings > Discord**.

- Movies and series: IMDb suggestion API and Cinemeta (title, year, IMDb
  rating, genres, poster, IMDb link).
- Music: Deezer search (title, artist, album, cover art, track link).

File names such as `Inception.2010.1080p.BluRay.x264-GROUP.mkv`,
`Breaking.Bad.S01E02.720p.WEB-DL.mkv` or `The Weeknd - Blinding Lights.mp3`
are recognised. If nothing is found or there is no network connection, the
status quietly falls back to the local tags and file name.

## Download

Download `Runa-1.0.0-windows-x64.zip` from the [releases page](https://github.com/Sectorfive03/Runa/releases), extract it anywhere and run `runa.exe`.
The archive is self-contained: Qt, KDE Frameworks, libvlc, its plugins and
yt-dlp are all included. Windows 10 or newer, 64-bit, is required.

## Install on Windows

Runa installs per user, so no administrator rights are needed. After building
and bundling (or unpacking the release zip as `dist`), run:

```powershell
powershell -ExecutionPolicy Bypass -File packaging\windows\install.ps1
```

The installer copies Runa to `%LOCALAPPDATA%\Programs\Runa`, adds Start Menu
and Desktop shortcuts, registers media files so Runa appears under *Open with*
and *Settings > Apps > Default apps*, and creates an entry in
*Settings > Apps* for uninstalling. Type `runa` in the Run dialog (Win+R) or
open a media file with Runa to start it. Running the script again upgrades the
installation in place.

Useful options:

- `-Dist <folder>` – install from a different bundle folder.
- `-InstallDir <folder>` – choose a different destination.
- `-NoDesktopShortcut` – skip the Desktop shortcut.

To uninstall, use *Settings > Apps > Installed apps > Runa > Uninstall*, or run
`powershell -ExecutionPolicy Bypass -File "%LOCALAPPDATA%\Programs\Runa\uninstall.ps1"`.
Your personal settings in `%LOCALAPPDATA%\runaplayer` are kept.

## Build from source

Runa targets Windows only. The supported toolchain is MSYS2 UCRT64.

Install [MSYS2](https://www.msys2.org/), open a **UCRT64** shell and install
the toolchain and libraries (Qt 6.9+, KDE Frameworks 6.24+ and libvlc 3.0.16+
are required; MSYS2 currently ships Qt 6.12, KDE Frameworks 6.33 and libvlc
3.0.24, which are the versions Runa is developed against):

```bash
pacman -Syu --needed git zip curl \
  mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf \
  mingw-w64-ucrt-x86_64-gettext-tools \
  mingw-w64-ucrt-x86_64-qt6-base mingw-w64-ucrt-x86_64-qt6-declarative \
  mingw-w64-ucrt-x86_64-qt6-5compat mingw-w64-ucrt-x86_64-qt6-svg \
  mingw-w64-ucrt-x86_64-qt6-shadertools mingw-w64-ucrt-x86_64-qt6-tools \
  mingw-w64-ucrt-x86_64-extra-cmake-modules \
  mingw-w64-ucrt-x86_64-kconfig mingw-w64-ucrt-x86_64-kcoreaddons \
  mingw-w64-ucrt-x86_64-kcrash mingw-w64-ucrt-x86_64-ki18n \
  mingw-w64-ucrt-x86_64-kiconthemes mingw-w64-ucrt-x86_64-kio \
  mingw-w64-ucrt-x86_64-kfilemetadata mingw-w64-ucrt-x86_64-kcolorscheme \
  mingw-w64-ucrt-x86_64-kwindowsystem mingw-w64-ucrt-x86_64-kirigami \
  mingw-w64-ucrt-x86_64-kdeclarative mingw-w64-ucrt-x86_64-kitemmodels \
  mingw-w64-ucrt-x86_64-qqc2-desktop-style mingw-w64-ucrt-x86_64-breeze-icons \
  mingw-w64-ucrt-x86_64-kdsingleapplication \
  mingw-w64-ucrt-x86_64-ffmpeg mingw-w64-ucrt-x86_64-vlc
```

Configure, build and bundle:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
bash packaging/windows/bundle.sh build/bin/runa.exe dist
```

`build/bin/runa.exe` can be run from the UCRT64 shell once
`C:\msys64\ucrt64\bin` is on `PATH`. `dist/` is the portable folder:
`runa.exe` together with everything it needs. The bundler downloads
`opengl32sw.dll` and `yt-dlp.exe`; set `SW_OPENGL_DLL` and `YTDLP_EXE` to use
local copies instead. Zip the folder to get a portable build.

### Troubleshooting hardware acceleration

Set `RUNA_VLC_VERBOSE=1` before starting Runa to get the libvlc log, including
which hardware decoder was chosen, for example:

```
using hw decoder module "d3d11va"
Using D3D11VA (AMD Radeon RX 9060 XT, ...) for hardware decoding
Created the D3D11 device
```

If a GPU driver has trouble with Direct3D 11, switch *Settings > Playback >
Hardware decoding* to **DXVA2**, **Software (disabled)**, or **Automatic**.

## Configuration

Settings, shortcuts and the media library live in `%LOCALAPPDATA%\runaplayer\`:

- `runaplayer.conf` – general settings, including Discord and playback options
- `shortcuts.conf` – keyboard and mouse shortcuts
- `runaplayer.db` – playlist and watch history
- `playlist.json`, `playlists/` – current playlist

## License

Runa is licensed under GPL-3.0-or-later. It is based on Haruna by George
Florea Bănuș and uses Qt, KDE Frameworks, libvlc and other open source
libraries. See the source files for individual copyright notices.

Created and maintained by Sectorfive.
