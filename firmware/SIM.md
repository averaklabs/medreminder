# SIM.md: desktop simulator for the MedReminder UI (macOS)

Build plan for Claude Code. Goal: run the real `main/` UI and dose logic in a window on the Mac
(ULTRON), with stubs for Matter, Thread, BSP, NVS and FreeRTOS. Rebuild in seconds, no flashing.
Follow CLAUDE.md "How the user works": one phase at a time, say how to tell it worked, wait.

**Status (2026-12-05):** Phases 1-5 done and checked by the user; "Done means" done (run.sh,
CLAUDE.md "Simulator"). Phase 6 (headless) not built. Additions beyond this plan: `--key`,
`--click`, `--shot`, `--exit-after`, key X (screenshot), `uart_link_sim.c`, the real `fw_version.c`
(with `esp_app_desc.h` shim) instead of a stub, no host keyboard input on rect.

## Scope

In: `ui*.c`, `ui_theme.c`, `doses.c`, `dose_colors.c`, `fonts/`, `icons/`, `images/`, compiled
**unchanged** from `main/`. Two layouts:
- `sim_round`: c6_round node. 240x240, ROLE_NODE, LAYOUT_ROUND, no touch.
- `sim_rect`: c5_waveshare main unit. 320x240 landscape (BSP_LCD_ROTATION is ROTATE_90),
  ROLE_MAIN, LAYOUT_RECT, mouse = touch.

Out: Matter, Thread, node sync over the air, audio output, real IMU signal handling, display timing
(LVGL vs CHIP task starvation). Those stay on hardware.

Rule: **no edits to `main/` to make the sim build.** If a file can't compile against the shims,
fix the shim. If a change in `main/` is truly needed, stop and ask the user first.

## Layout

```
firmware/sim/
├── CMakeLists.txt      two executables, sim_round and sim_rect
├── lv_conf.h           generated from the board sdkconfig (see Phase 1)
├── sim_main.c          SDL window, input, keyboard commands, main loop
├── shim/               fake IDF headers, found before anything real
│   ├── sdkconfig.h         per target via -DSIM_LAYOUT_ROUND / -DSIM_LAYOUT_RECT
│   ├── esp_log.h, esp_err.h, esp_timer.h, esp_chip_info.h, esp_flash.h, esp_psram.h,
│   │   esp_heap_caps.h, esp_rom_crc.h, nvs.h, nvs_flash.h
│   ├── freertos/FreeRTOS.h, task.h, semphr.h, idf_additions.h
│   └── bsp/esp-bsp.h       display start/lock/show, brightness, BSP_* macros per layout
└── stubs/              host versions of the hardware-facing modules
    ├── matter_dev_sim.c, matter_info_sim.c, node_sync_sim.c, imu_shake_sim.c,
    ├── time_sync_sim.c, audio_sim.c, fw_version_sim.c, sim_time.c
```

Build: `cmake -S sim -B build/sim && cmake --build build/sim -j`, run `build/sim/sim_round`.
Deps: `brew install sdl2 cmake` (check first, they may already be there).

## LVGL

- Version **9.5.0** exactly (the firmware's `boards/c6_round/dependencies.lock`). Pull it with CMake
  FetchContent at tag `v9.5.0`; do not use lv_port_pc_vscode's submodule (different version).
  Use lv_port_pc_vscode only as a reference for the SDL setup.
- Driver: LVGL's built-in SDL (`lv_sdl_window_create`, `lv_sdl_mouse_create`,
  `lv_sdl_keyboard_create`). `lv_sdl_window_set_zoom(disp, 2)` by default, `--zoom N` to change.
- `LV_USE_OS LV_OS_PTHREAD`. `lv_timer_handler()` runs on the main thread (SDL on macOS needs that);
  `ui_init_task` runs on a pthread from the xTaskCreate shim and takes `lv_lock()` via the BSP shim.
- lv_conf.h: generate from `build/c6_round/sdkconfig` (and check against c5_waveshare's): every
  `CONFIG_LV_*` becomes the matching `LV_*` define. Color depth 16. Keep the generator as
  `sim/tools/gen_lv_conf.py` so it can be rerun when the board config changes.

## Shims (behavior that matters)

- `bsp_display_start_with_config()`: create the SDL window at the layout's size, return the display.
  `bsp_display_lock/unlock` -> `lv_lock/lv_unlock`. `bsp_display_show()` -> ESP_OK.
  Brightness get/set: store the value, print it, dim the window overlay to match.
  `bsp_i2c_get_handle()` -> NULL. `BSP_CAPS_AUDIO` defined for rect only, `BSP_CAPS_IMU` for round
  only, matching the real BSPs. Define `bsp_display_cfg_t`, `ESP_LV_ADAPTER_DEFAULT_CONFIG()` and
  the tear-avoid enum so `ui.c` compiles as is.
- Round mask: after each refresh, paint black outside the 240px circle (an LVGL layer on top or an
  SDL post-draw). Content clipped on the real GC9A01 must look clipped here.
- `nvs.h`: real persistence. One file per namespace/key under `~/.medreminder-sim/<layout>/`.
  `--reset` wipes that folder. Implement only what `main/` calls: open, close, commit, get/set_blob
  (grep again at build time for anything new).
- FreeRTOS: `xTaskCreatePinnedToCoreWithCaps` -> detached pthread, `vTaskDeleteWithCaps(NULL)` ->
  `pthread_exit`, `vTaskDelay` -> usleep, `pdMS_TO_TICKS` identity on ms ticks, semaphores -> pthread
  mutex. Heap caps -> malloc.
- `esp_log.h`: ESP_LOGx print `I (ms) tag: msg` to stdout so it reads like serial_capture output.
- `sdkconfig.h`: round sets CONFIG_MEDREMINDER_ROLE_NODE, CONFIG_MEDREMINDER_UI_LAYOUT_ROUND,
  CONFIG_IDF_TARGET "esp32c6"; rect sets ROLE_MAIN, LAYOUT_RECT, CONFIG_IDF_TARGET_ESP32C5,
  CONFIG_SPIRAM. `--dose-test` is a CMake option that adds CONFIG_MEDREMINDER_DOSE_TEST.

## Clock

The point of the sim is testing time-driven behavior, so time is fake and controllable.
- `sim_time.c` keeps an offset from the real clock. Force-include `sim_time.h` on the `main/`
  sources: `#define time(t) sim_time(t)` (declared before `<time.h>` is pulled in, so time.h's own
  prototype becomes `sim_time`'s). Verify with `nm` that no `main/` object references `_time`.
- `time_is_valid()` -> true. `esp_timer_get_time()` -> real monotonic microseconds (animations stay
  real-time even when the wall clock jumps).
- Start time: `--at "2026-12-05 07:58"` (default: real local time).

## Keyboard (print this table at startup)

| Key | Does |
|---|---|
| S | Shake: next `imu_shake_take()` returns true (round only) |
| T / Shift+T | Clock +1 min / +1 hr |
| D | Clock to 23:59 (midnight rollover test) |
| H | Home request: queue "take" for the next due dose via `matter_dev_next_request` |
| U | Home request: "untake" the last taken dose |
| N | Toggle `node_sync_connected()` |
| P | Print `doses_get_snapshot()` as a table to stdout |
| Q | Quit |

`matter_dev_publish()` prints each change (dose, state, overdue flag) so Home-side effects show in the
log. `audio_play()` prints the sound name; plain beep on AUDIO_ALERT is optional.

## Phases (stop after each, report, wait)

1. **Skeleton.** CMake, LVGL 9.5.0 fetched, lv_conf generator, empty SDL window at 240x240 and 2x zoom.
   Check: window opens, LVGL label renders.
2. **Shims + compile.** All shims and stubs; `main/` sources compile and link for both targets with
   zero edits to `main/`. Check: build is clean, list any warnings that come from `main/`.
3. **Round runs.** `sim_round` shows the splash, fades to the round home, clock ticks.
   Check: screenshot (SDL window capture or `lv_snapshot` to PNG under `build/sim/shots/`) shown to
   the user beside a photo of the real node if they have one.
4. **Inputs + clock.** Keyboard table works; dose goes due -> overdue ring blinks (700ms timer) ->
   S takes it -> NVS keeps it after restart. Check: run with `--dose-test`, walk the sequence.
5. **Rect.** `sim_rect` with mouse as touch: home, menu, doses list, editor, settings, About.
   Check: edit a dose, restart, edit persisted.
6. **Optional: headless.** `sim_headless` for xiao_c6_dash: no LVGL, runs the `#else` branch of
   `ui.c` (doses task) with `uart_link.c` writing frames to a pipe/file instead of GPIO2.
   Only if the uart_link protocol needs testing; ask first.

## Done means

- `./sim/run.sh round|rect [--dose-test] [--at ...] [--reset]` builds if needed and launches.
- A short "Simulator" section added to CLAUDE.md (how to run, the key table, the no-edits-to-main rule).
- `build/sim/` and `~/.medreminder-sim/` are not committed (check .gitignore).
