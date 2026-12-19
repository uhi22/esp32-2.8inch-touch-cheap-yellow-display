# Logbook

Add one entry per work session, newest first. Each entry covers: **done**, **learned** (pitfalls, findings) and **next**.

---

## 2026-12-19 – Multi-network warning, modulation, modem version (status-frame layout 10)

**Done**
- Followed ccs32ebony to status-frame layout 10 (sniffer firmware v243+, live tag `261219-V249-0844`): parse the new
  WebSocket fields `sf.netN` / `sf.netWarn` (networks heard in the last second + two-or-more verdict) and
  `sf.mod.nego` (SOFs on a tone map the sniffer cannot decode). Added them to `buildFilter()`'s whitelist.
- Live page: added a red warning badge (right of the beacon line) — `"N networks!"` when two or more networks are
  present, or `"undecodable!"` when a link the sniffer cannot decode is active.
- Link page: added a networks/undecodable detail line, red when a warning is active.
- New **Versions** page (4th page): shows the ebony box firmware (moved off the Link page), the modem firmware type
  (sniffer/stock), the modem build tag (e.g. `261219-V249-0844`), the full modem version string, and the display's
  own build stamp. Modem identity comes from the `status` message's `modem.{ver,tag,fw}`.
- Enabled processing of the `status` message type (was ignored); whitelisted `modem.ver/tag/fw`. Added `net`, `nego`
  and `modem=fw/tag` to the 10 s `[stat]` serial line.
- Compiled (`huge_app`, 38 % flash) and flashed to COM8. Verified on the wire with two live networks:
  `net=2! nego=0 modem=sniffer/261219-V249-0844`.

**Learned**
- The CYD gets `modem.ver` only from the `status` message (`buildStatus` on ebony); `sf` comes from a separate
  `sniffer` message. The sketch's dispatch dropped `status` entirely, and the JSON `Filter` drops any key not
  whitelisted — both had to change for the modem version to arrive.
- `modem.version()` is the long VS_SW_VER string; `modem.snifferTag()` is the short build tag — the tag is the
  useful at-a-glance "which build" indicator.
- COM port moved to **COM8** this session (ebony box was COM7). Check `board list` every time, as the readme says.

**Next**
- Owner: eyeball the Live warning badge and the Versions page on the screen.
- Consider a true per-network list when two networks are present (SNID + CCo), beyond the count.

---

## 2026-11-23 – Project setup

**Done**
- Created `readme.md` with board facts (ESP32-2432S028R, pin map, variants) and project rules
- Created `doc/logbook.md`, `doc/backlog.md` and `CLAUDE.md`
- Decisions: Arduino CLI as toolchain, LovyanGFX for display + touch, landscape (320×240), left/right edge taps to switch pages, English, owner handles git

**Learned**
- Arduino CLI 0.34.0 comes with the Arduino IDE (not on PATH). ESP32 core 3.0.2 is already installed.
- The board shows up on COM7 (may change)
- Our board has micro-USB + USB-C, so it most likely has the ST7789 driver (inverted colors)
- The touch controller (XPT2046) has its own SPI bus (GPIO 25/32/39/33), separate from the display (GPIO 14/13/12/15)
- Chose LovyanGFX over TFT_eSPI: its setup lives in the sketch, and TFT_eSPI has issues with ESP32 core 3.x

- Installed LovyanGFX 1.2.36. Created `cyd_demo/cyd_demo.ino` (Hello World + color bars + touch coordinates), using `LGFX_AUTODETECT`
- Compiled (419 KB, 31 % flash) and flashed to COM7
- Serial output: `Board id: 46` (= Sunton ESP32-2432S028), 320 × 240, display ID `0xFF000000`, so the chip is **ILI9341**, not ST7789

**Learned (part 2)**
- LovyanGFX autodetect already knows both CYD variants (ILI9341 and ST7789), including the touch pins and calibration (x 300–3900, y 3700–200)
- Compiling with `DebugLevel=info` fails in LovyanGFX's `Bus_HUB75.inl` (`ets_printf` not declared with core 3.0.2). Use the default debug level.
- To read the serial output without the monitor: open COM7 with PowerShell `SerialPort`, then pulse RTS to reset the board

- Checked on the hardware: **colors correct** (no inversion needed), **touch mapping correct**
- Replaced autodetect with a fixed config in `cyd_demo/LGFX_CYD.h` (ILI9341, invert off, panel offset_rotation 2, touch calibration from autodetect)
- Built the demo: 4 pages (Colors, Fonts, Shapes, Touch test), header with "n/4 title" and `<` `>`, left/right 64 px tap zones to switch pages (wraps around). Compiled (410 KB, 31 % flash), flashed, boots to "Page 1: Colors".

- Owner checked all four pages: everything fine
- Page framework now has optional `onTouch` and `tick` callbacks per page
- Added page 5 "Light & LED": LDR value + bar, RGB LED sliders, auto backlight button. Flashed (420 KB, 32 % flash).
- LDR reads 0 in normal room light (known weak circuit), so it needs a test in the dark
- Added a table of further board features to the readme

- Owner tested the LDR: **always 0**, in bright and in dark rooms. It showed 17 once when touched (probably static discharge). So the LDR is not usable without a hardware fix.
- Read the ccs32ebony project (readme, concept, web-ui, webui/session source). It already has a Wi-Fi AP + JSON WebSocket (`ws://192.168.4.1/ws`, protocol 1, max 4 stations, ping every 10 s, 30 s idle timeout, snapshot up to ~2 KB at 1 Hz, up to ~60 msg/s).
- Wrote `doc/plan_use_as_ebony_display.md`: the CYD joins as a read-only WebSocket viewer, no ebony changes needed. It covers the options compared, the data model, 7 pages, resources, steps and open questions.

- Owner accepted the plan as proposed (decisions recorded in the plan, section 7)
- Installed `WebSockets` 2.7.2. Created sketch `ebony_display/` (link test): joins ebony's AP, connects `/ws`, counts message types, pings every 10 s, reconnects after 5 s without `status`. The screen shows Wi-Fi/box state, links, frame rate, type counters and heap. The RGB LED is green when live, red when the box is silent, blue with no link.
- Added `cyd_config.example.h` + local `cyd_config.h` (ebony's AP password) + `.gitignore`
- With Wi-Fi the sketch is 1.16 MB (88 % of the default partition), so it uses `PartitionScheme=huge_app` (36 %)
- Flashed and ran it: **ebony was not powered** (SSID `ccs32ebony` not visible from the PC either), so the link itself is not tested yet. Free heap ~256 KB.

- Correction: ebony was powered before the second upload. **Link test passed**:
  - The CYD shows "connected", the LED is green.
  - Serial, read without reset (RTS/DTR low) over 5 min: 1800 frames, status +296 and session +296 (≈ 1 Hz each), ≈ 4 frames/s in total without a session (the rest presumably `sniffer` at 2 Hz).
  - Largest frame 540 bytes (idle snapshot), no disconnects, no Wi-Fi drops, heap steady at 251–253 KB. Total link time ≈ 7.5 min.
  - `msg`/`event` stay 0 without a charging session, as expected.

- Owner started quick bench sessions (random keys, new session every few seconds).
- Beacons: found in `sniffer.sf.beacon` (status frame of the unjoined sniffer build). Rate = Δbeacon / Δ(`sf.seq` × 250 ms), i.e. on the **modem clock** over ~2 s. Measured ≈ 25 beacons/s.
- Built `ebony_display` with ArduinoJson (filter, no identifiers kept) and the serial command `dump <type>`. Data types are in `ebony_model.h` (the Arduino prototype generator otherwise puts prototypes before the structs → "'Opt' does not name a type").
- Pages now: **1 Live** (phase strip, phase + duration, present vs target U/I, power, target power, SoC ring, **beacon meter**, last message), **2 Charge parameters** (car vs charger, handshake, energy mode), **3 Link** (link stats + sniffer details).
  - The owner asked to put the beacon meter on the Live page and drop the beacon chart.
  - Live values come from the snapshot *and* each `msg`; a value wins only if it is newer (box ms). Grey after 3 s, "Stopped/Finished in <phase>" after 10 s without V2G (same rules as the tablet UI).
  - Charge parameters keep the last values across sessions (ebony empties `cpd` at each new session), marked "current" or "from session N".
  - Box clock is taken from `session`/`sniffer` `ms` only, not from replayed `msg`.
- Seen data (bench): car 410 V / 125 A, full/bulk SoC 100/80, energy mode 3 (DC extended); charger 200–450 V, 1–200 A, 10 kW; DIN 70121, handshake OK. The simulated car sends SoC 0.
- Flashed (1.20 MB, 38 % of huge_app). Heap steady ≈ 251 KB, no JSON errors.

- Bug (owner): the bottom line of the Live page left old text behind when it got shorter ("ago ago ago").
  - Cause: the line was wider than the area cleared before each redraw (206 px, Font0 with long message names).
  - Fix: `textCached` remembers the width it drew last and clears at least that much. The bottom line now uses the full width. The phase line reads "Stopped: <phase> <time>", so it stays shorter.
  - Flashed.

**Next**
- Owner checks the Live and Charge parameter pages on the screen
- Then: Timing page, Chart page (plan step 4)
