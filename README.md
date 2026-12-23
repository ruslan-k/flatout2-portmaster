# FlatOut 2 — PortMaster (ARM64 + Cortex-A35 `libfo2_d3d9opt` Optimizer for R36S / ArchR)

Native **ARM64 (`aarch64`)** PortMaster port of **FlatOut 2** (PC, Zoom Platform build, static recompilation `v2.3.2` based on [manuelpllull/flatout2-portmaster](https://github.com/manuelpllull/flatout2-portmaster)), enhanced with a custom **Cortex-A35 / NEON `LD_PRELOAD` optimizer plugin (`libfo2_d3d9opt.so`)** and tuned specifically for **R36S (RK3326 / Mali-G31, 640×480)** on **ArchR / ArcherOS** (Wayland/Sway + PipeWire + `libmali`), while keeping automatic compatibility with **ROCKNIX**, **dArkOS**, and **Knulli**.

> **Important:** This repository and its releases contain **no copyrighted game files** (`FlatOut2.exe`, `d3dx9_30.dll`, `*.bfs`, and personal `*.sav` files are strictly excluded). You must supply your own legally owned Windows PC copy of *FlatOut 2* (Zoom Platform / matching `fo2-zoom` executable).

---

## Features & Optimizations

### 1. Custom `libfo2_d3d9opt.so` Cortex-A35 + NEON Optimizer (`opt-src/`)
Compiled specifically with `-target aarch64-linux-gnu.2.28 -mcpu=cortex_a35 -O3`, loaded transparently via `LD_PRELOAD` (toggleable via `FO2_D3D9_OPT=0`) while leaving 100% of upstream's PGO-compiled guest code in `fo2.aarch64` untouched:

- **19/19 hot-patched `d3d9_gles` + video hooks:**
  - **Lazy FBO binding** and **flat state blocks**
  - **Dirty-state GL tracking** (`gl_state_cache.h`) to cut redundant Mali-G31 driver calls
  - **Cached vertex layouts** & **fast uniform packing**
  - **Cached static-VB frustum & sub-pixel culling** (`offscreen` / `<3.0 px` triangle culling)
  - **ARM64 NEON VP3 video decoder blit (`fo2_video_opt.h`):** replaces `fo2_video_available` / `fo2_video_decode_frame` / `fo2_video_close` with a **2-row × 16-pixel ARM64 NEON YUV420p → BGR24** converter (`vst3q_u8` stores, 4× less chroma work) for smooth intro/menu video playback on RK3326.

### 2. R36S / ArchR Integration (`portmaster/FlatOut 2.sh`)
- **Wayland/Sway + Direct Scanout:** auto-detects Wayland (`SDL_VIDEODRIVER=wayland`, `MALI_WAYLAND_AFBC=0`), hands off fullscreen focus from `archr-launcher` to `fo2.aarch64` via `swaymsg`, and falls back cleanly to `KMSDRM` + `alsa` on dArkOS / non-Wayland systems.
- **PipeWire audio tuning:** `SDL_AUDIODRIVER=pulseaudio`, `PULSE_LATENCY_MSEC=60`, `FO2_AUDIO_DELAY_MS=50` (0 dry spells in gameplay logs).
- **R36S native analog gamepad + button swap:** ships pre-configured DirectInput gamepad bindings (`pad/am444956444950000000000000028e045e.dat`) and `FO2_SWAP_ABXY=1` for R36S physical face button positions.
- **Automatic performance boost & clean restore:** boosts CPU (`1416 MHz`), DMC (`666 MHz`), and GPU (`650 MHz`) while running, keeps Wi-Fi awake for LAN play, and cleanly restores all governors and power settings on exit.
- **Pre-tuned R36S visual defaults:** syncs `Savegame/device.cfg` to `640×480` and sets RK3326-friendly visuals in `Savegame/options.cfg` (set `FO2_KEEP_SETTINGS=1` in `fo2.env` to keep custom menu settings).

### 3. Measured Performance on R36S (ArchR, RK3326 @ 1416 MHz, 640×480 100% scale)
- **Default playable mode (`--cap=30`):** steady **30.0 FPS** (`33.33 ms/frame`, `~14 ms` game-thread CPU, `~7.5 ms` GL driver CPU in typical races; 0 audio dry spells).
- **Heavy 8-car race start (`600–711 draws/frame`, uncapped `--cap=0`, `FO2_SWAP_INTERVAL=0`):** **`30.85 FPS`** average across the heaviest 360 opening race frames, climbing to **`35–44 FPS`** as cars spread out.
- **Note on RK3326 CPU affinity:** `fo2.aarch64` intentionally pins its threads to Cores 1–3 (`sched_setaffinity`) to keep Core 0 dedicated to OS IRQs and audio. Keep Linux's default IRQ routing (CPU0) for best performance.

---

## Requirements

- **Handheld:** 64-bit ARM (`aarch64`) Linux handheld with PortMaster, OpenGL ES 3.x, and glibc ≥ 2.28 (tested on **R36S** with **ArchR / ArcherOS**; supports ROCKNIX, dArkOS, Knulli).
- **Game files:** Your legally owned Windows PC copy of *FlatOut 2* (**Zoom Platform** / matching `fo2-zoom` `FlatOut2.exe` `3,004,832` bytes):
  - `FlatOut2.exe`
  - `d3dx9_30.dll`
  - `filesystem`
  - `data.bfs`
  - `langpack.bfs`
  - `zoom_platform.bfs` (if present)

---

## Installation

### Option 1 — Download Ready Package from Releases (recommended)

1. Download `FlatOut2-PortMaster-v2.3.2-opt1-R36S-ArchR.zip` (~29.5 MB) from [GitHub Releases](https://github.com/ruslan-k/flatout2-portmaster/releases/latest).
   *(The `95 MB` uncompressed upstream `fo2.aarch64` binary is distributed in the Release `.zip` rather than committed into Git history.)*
2. Extract into your handheld's `ports/` folder (e.g., `/storage/games-external/ports/` or `/roms/ports/`):
   ```text
   ports/
   ├── FlatOut 2.sh
   ├── FlatOut 2.png
   └── flatout2/
       ├── fo2.aarch64
       ├── libfo2_d3d9opt.so
       ├── fo2.env
       ├── port.json
       ├── pad/am444956444950000000000000028e045e.dat
       └── gamedata/
           ├── Savegame/device.cfg
           ├── Savegame/options.cfg
           └── <-- copy FlatOut2.exe, d3dx9_30.dll, filesystem, *.bfs here
   ```
3. Copy your PC *FlatOut 2* game files into `ports/flatout2/gamedata/`.
4. Launch **FlatOut 2** from your handheld's Ports menu.

### Option 2 — Build `libfo2_d3d9opt.so` & Package from Source

```bash
git clone https://github.com/ruslan-k/flatout2-portmaster.git
git clone https://github.com/manuelpllull/flatout2-portmaster.git upstream-flatout2

cd flatout2-portmaster
UPSTREAM_DIR=../upstream-flatout2 ./opt-src/build.sh

# Place upstream v2.3.2 fo2.aarch64 into prebuilt/fo2.aarch64, then package:
./package.sh v2.3.2-opt1
```

---

## Optional Settings (`ports/flatout2/fo2.env`)

Edit `ports/flatout2/fo2.env` with `KEY=VALUE` lines (no `export` needed):

| Variable | Default (R36S) | Description |
| :--- | :---: | :--- |
| `FO2_CAP` | `30` | Frame rate limit (`30`, `60`, or `0` for uncapped) |
| `FO2_RENDER` | `640x480` | Render resolution (synced to `Savegame/device.cfg`) |
| `FO2_D3D9_OPT` | `1` | Set to `0` to disable `libfo2_d3d9opt.so` (`LD_PRELOAD`) |
| `FO2_SKIP_LOGO` | `1` | Skip intro logos on boot |
| `FO2_VIDEOS` | `1` | Set to `0` to skip intro videos entirely |
| `FO2_KEEP_SETTINGS` | `0` | Set to `1` to prevent launcher from resetting visual quality in `options.cfg` |
| `FO2_SWAP_ABXY` | `1` | Swap A/B and X/Y face buttons for R36S physical layout |
| `FO2_SHOW_FPS` | `0` | Set to `1` to show on-screen FPS meter |

---

## Credits & License

- **Original Game:** Bugbear Entertainment / Empire Interactive / THQ Nordic (*FlatOut 2*). No copyrighted game assets are included.
- **ARM64 Static Recompilation (`flatout2-portmaster` v2.3.2):** [manuelpllull](https://github.com/manuelpllull/flatout2-portmaster) / `badcats72` (MIT License) using [pcrecomp](https://github.com/sp00nznet/pcrecomp).
- **`libfo2_d3d9opt.so` Cortex-A35 / NEON Optimizer & R36S / ArchR Launch Script:** [ruslan-k](https://github.com/ruslan-k) (MIT License).
- See [`LICENSE`](LICENSE) and [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for full details.
