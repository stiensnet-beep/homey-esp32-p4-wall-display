# Changes to esphome-p4-csi-camera

`firmware/components/p4_csi_camera/` is a copy of [sullb/esphome-p4-csi-camera](https://github.com/sullb/esphome-p4-csi-camera), commit 461aa9b (MIT, see its LICENSE), taken on 11 December 2026. Tested on the Guition JC8012P4A1C_I_W_Y with the OV02C10 camera, ESP-IDF 5.5.6, chip revision v3.2. The original Dutch notes are in `HERKOMST.md` in that folder.

1. **Pinned esp-video-components.** `esp_video`, `esp_cam_sensor` and `esp_ipa` are pinned to commit 76da506 instead of `master`. The July version (67bdb9b) fails on ESP-IDF 5.5.6 with chip revision v3: "failed to configure format conversion" in the CSI bridge.
2. **Linker fix.** `p4_csi_camera.cpp` references `ov02c10_detect`, so the linker keeps the OV02C10 driver. Without it the driver was missing, `/dev/video0` did not appear and the log said "VIDIOC_G_FMT failed".
3. **Real exposure and gain.** The driver wrote OV5647 registers and had no working exposure control. `ov02c10_sensor.c` now has exposure in lines (0x3501/0x3502), analog gain 1–15.5× and digital gain up to 62× (0x3508–0x350c) as a table, line time and defaults in `isp_info`, and a longer frame (VTS × 4, about 7.7 fps) for low light. The OV5647 registers are no longer written.
4. **ISP tuning.** `ov02c10_ipa/` is a small IDF component with an `esp_ipa` tuning file (`ov02c10_default.json`): auto exposure, white balance, black level, gamma, colour matrix and noise filter. The values are taken from the SC2336 and set loosely; they are not calibrated for the OV02C10. The software white balance in `p4_csi_camera.cpp` was removed.
5. **Camera next to the display.** New option `i2c_id`: `esp_video` uses ESPHome's I2C bus (shared with the touch controller on GPIO7/8) instead of opening its own. If `esp_ldo:` is in the YAML, `esp_video` does not claim the MIPI PHY power itself (`dont_init_ldo`). If `mipi_dsi` is loaded, `CONFIG_CAM_CTLR_MIPI_CSI_ISR_CACHE_SAFE` is set.
6. **Single photos are served at once**, at `max_framerate`, instead of waiting for `idle_framerate`.
7. **Live image on the screen.**
   - The stream only runs while something wants frames (live view, photo or API stream) and stops 5 s later (`VIDIOC_STREAMOFF`). Restart re-queues all buffers and calls `VIDIOC_STREAMON`. `idle_framerate` no longer does anything.
   - `VIDIOC_DQBUF` no longer blocks (`VIDIOC_S_DQBUF_TIMEOUT` = 0). Each round takes all ready frames and uses only the newest.
   - `set_preview(true/false)` and `set_preview_callback()`: the newest frame (raw RGB565) is held and announced, so LVGL can draw it without a copy. A callback with `nullptr` means the frame is no longer valid. Used in `muur.yaml` and `muur.h`.
   - A photo waits 0.8 s after starting, so exposure has settled.

**Required in your YAML:** `CONFIG_LOG_DYNAMIC_LEVEL_CONTROL: "y"` (see `muur.yaml`). Without it `esp_ipa` writes debug lines for every frame and the board restarts (task watchdog on loopTask).
