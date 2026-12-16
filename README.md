# OSD in Camera View Before Loss

Standalone TinkerGlass mod for DJI Goggles 3 (zv902), firmware `01.00.1600` (build 38460). It adds the goggles’ OSD to the 30-second Camera View Before Loss clip.

## Setup

1. Install the mod ZIP from [Releases](https://github.com/felizey/tinkerglass-mod-osd-in-30-sec/releases) through TinkerGlass.
2. On the goggles, open **More → tinkerglass → Mods → OSD in Camera View Before Loss** and turn on the **OSD in Camera View Before Loss** switch.
3. In **Settings → Camera → Advanced Camera Settings**, turn on **Camera View Recording** before starting the live view session. Keep it enabled during the session.

Open **Settings → Safety → Camera View Before Loss** to play the saved clip.

The mod selects the 1920 × 1080 display writeback source when the background recorder starts. If Camera View Recording is disabled or the recorder source cannot be read, DJI’s start path runs directly. If starting with the new source fails, the mod tries the previous source. Changes to the mod setting take effect after the goggles UI reloads. The status card shows the mod setting.

## Build

From a TinkerGlass checkout with its dependencies and the Android NDK installed:

```sh
./tg dev pack --dir=../tinkerglass-mod-osd-in-live-view-before-loss
```

The package is written to `out/tinkerglass-mod.zip`.
