# Custom `v1.1.4` Build: Timelapse + Aspect 18 Ratios & Guides + REC Timer + Experimental Desqueeze

> **Important Technical Status**
> - **Built-in Intervalometer / Time-lapse (`ZVP_FEAT_TIMELAPSE`)**: Uses the camera's verified BT Remote Shutter bridge (`fb_remote_shutter_exec`), `exposure_seq`, and `write_still_seq` hooks already proven in Focus Bracket and Film Bracket.
> - **Experimental Anamorphic Desqueeze (`Display -> Aspect -> Desq`)**: Unverified experimental prototype hooking `VdfCh(41)::setYUVLayout` (`dst_y` / `dst_h`). Defaults to **`OFF`** and automatically falls back to Sony stock parameters if rejected (`rc != 0`). Must be checked on hardware via `--logs` (`[aspect] exp_desq ...`).
> - **Note on Video Shutter Angle (`180°` rule)**: **Not included** because Sony's Video/S&Q AE routine (`[EC_ctx+0x2e0]` modes `1..3`) is bypassed in `src/zvp_safety_shutter.c` and `include/zvp_video_meta.h` confirms there is no verified video shutter-speed read/write path in `v1.1.4`.

---

## 1. What Was Added

### A. Built-in Intervalometer / Time-lapse (`Tools -> Timelapse`)
- **Tools Menu Card & Subpage**: Added a **`Timelapse`** card to the Tools tab (`src/ui/page_sound.c`) plus a dedicated config subpage (`src/ui/page_timelapse.c`):
  - **Interval**: `1s` to `300s` (`1, 2, 3, 4, 5, 8, 10, 15, 20, 30, 45, 60, 90, 120, 180, 300`)
  - **Shot Count**: `10` to `999` or **`Unlimited` (`0`)**
  - **Start Delay**: `0s`, `2s`, `5s`, `10s`
  - **Start / Stop**: Non-blocking cadence timer (`shot_start_ms + interval_sec * 1000`) + live shooting **HUD** with countdown and single-tap/OK `Stop(OK)`.
- **Persistence & Safety**: Saved in `/setting/zvp/zvp_timelapse.cfg` (`zvp_prefs.bin` untouched). Automatically cancels and releases the virtual shutter if entering Playback, starting Movie recording, shutting down, or if Focus Bracket / Film Bracket / Double Exposure is active.

### B. Aspect Workbench: 18 Ratios (`4:3`, `1.85:1`, `2:1`, `1.66:1`, `14:9`, `2:3`) + Guides + Experimental Desqueeze
- **18 Framing Ratios** (`Display -> Aspect`, `src/zvp_aspect.c`, `src/ui/page_aspect.c`): Added the missing **`4:3`**, **`1.85:1`**, **`2:1`**, **`1.66:1`**, **`14:9`**, and **`2:3`** presets (`3 × 6` grid) while keeping indices `0..11` backward-compatible.
- **Extra Guides**: Added **`Crosshair (+)`**, **`90% Safe`**, and **`Dual 9:16`** (vertical social safe box inside horizontal frames) to `Guide`.
- **Experimental Anamorphic Desqueeze (`Desq: OFF / 1.33x / 1.50x / 1.80x / 2.00x`)**: Persisted in `cfg.aspect_reserved[2]`, adjusts Aspect Mask overlay coordinates (`src/zvp_aspect.c`), and attempts vertical compression via `VdfCh(41)::setYUVLayout` (`src/zvp_entry.c`).

### C. Live Movie Recording Timer (`System -> REC Timer`)
- Toggle **`REC Timer`** on the **System** tab (`src/ui/page_settings.c`, persisted in `cfg.temp_reserved[1]`).
- Polls `zvp_hal_is_movie_recording()` every `200ms` (`src/zvp_entry.c`) and displays a red **`REC 00:00`** elapsed timer in the top-right status HUD (`src/ui/overlay_status.c`) alongside `AWB-L` and temperatures.

---

## 2. How to Compile the `.so` Binary

### Option A: Cloud Build via GitHub Actions (Recommended on Windows)

1. Sign in to GitHub and **Fork** `https://github.com/nolan2628/ZVE10-Plugin` to your own GitHub account.
2. Open the **Actions** tab on your fork and enable workflows.
3. Push the patched clone (`C:\Users\TonnKunn\.gemini\antigravity\scratch\ZVE10-Plugin-anamorphic-exp`) to your fork (replace `<your-username>`):
   ```powershell
   cd C:\Users\TonnKunn\.gemini\antigravity\scratch\ZVE10-Plugin-anamorphic-exp
   git remote set-url origin https://github.com/<your-username>/ZVE10-Plugin.git
   git add -A
   git commit -m "feat: add intervalometer timelapse and experimental anamorphic desqueeze"
   git push origin main
   ```
   *(If your fork uses a different branch, e.g. `git push origin HEAD:main`.)*
4. Go to **Actions -> Custom Plugin Build -> Run workflow**, choose:
   - `profile`: **`FULL`** (or `CUSTOM` and check `feat_timelapse` + `feat_aspect` + other features you want)
   - `language`: **`en`**
5. Download the build artifact `.zip` and extract `libzve10plugin.so` into `build-release\libzve10plugin-full-en-custom.so`.

### Option B: Local Build on Linux / WSL2

```bash
git submodule update --init --recursive

cmake -S . -B build-host -DZVP_BUILD_HOST_TESTS=ON
cmake --build build-host -j
ctest --test-dir build-host --output-on-failure

cmake -S . -B build-arm-en -DCMAKE_TOOLCHAIN_FILE=cmake/zve10_arm_soft.cmake -DZVP_LANG_EN=ON
cmake --build build-arm-en -j

uv run --with pyelftools python tools/verify_elf_abi.py build-arm-en/libzve10plugin.so
```

---

## 3. How to Apply & Test on Your Sony ZV-E10

Connect via USB in **Mass Storage** mode (`libusbK` installed via Zadig) and run commands **one at a time**:

```powershell
# 1. Verify ABI
uv run --with pyelftools python tools/verify_elf_abi.py build-release/libzve10plugin-full-en-custom.so

# 2. Check camera connection
uv run python tools/probe_zve10_runtime.py --preload-status

# 3. Stage to /log/libzve10plugin.so and reboot
uv run python tools/probe_zve10_runtime.py --so build-release/libzve10plugin-full-en-custom.so --stage-tmp
uv run python tools/probe_zve10_runtime.py --enable-preload
uv run python tools/probe_zve10_runtime.py --reboot

# 4. Wait ~5+ seconds after boot, then check logs
uv run python tools/probe_zve10_runtime.py --logs
```

- **Test Intervalometer**: Set lens to **MF** and exposure to **M** (recommended), open plugin menu -> **Tools -> Timelapse**, set Interval / Shots / Delay, and press **Start**.
- **Test Experimental Desqueeze**: Open plugin menu -> **Display -> Aspect -> Desq**, toggle `1.33x`–`2.00x`, and run `--logs` to check `[aspect] exp_desq ...`.

---

## 4. Revert to Official Stock `v1.1.4`

```powershell
uv run python tools/probe_zve10_runtime.py --so build-release/libzve10plugin-full-en.so --stage-tmp
uv run python tools/probe_zve10_runtime.py --reboot
```
