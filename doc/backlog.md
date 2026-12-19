# Backlog

Tasks, ideas and known bugs. Move finished items to *Done* with the date.

## Open questions

_(none)_

## Step 1 – Demo

- [ ] Confirm the RGB LED sliders on page 5 work

## Step 2 – ebony display (see [plan_use_as_ebony_display.md](plan_use_as_ebony_display.md))

- [ ] Owner: check Live page (with beacon meter) and Charge parameters page on the screen
- [ ] Owner: check the Live multi-network warning badge and the new Versions page on the screen
- [ ] Per-network list when two networks are present (SNID + CCo), not just the count
- [ ] Phase strip: follow `msg` names at once (now: phases from the 1 Hz snapshot)
- [ ] RGB LED by session state (green = CurrentDemand, yellow = setup, red = box silent)
- [ ] Timing page, Chart page with history ring
- [ ] Charge parameters, Energy, Messages, Box status pages
- [ ] Field test together with the tablet

## Ideas / later

- [ ] RGB LED shows the current page color
- [ ] Share `LGFX_CYD.h` between both sketches (local library + `--library`) instead of two copies
- [ ] LDR hardware fix (change R15), then retest. Today it reads always 0.
- [ ] Tone on the speaker when touched
- [ ] Use the BOOT button (GPIO 0) as an extra input
- [ ] I2C sensor on connector CN1 (GPIO 22/27)
- [ ] Deep sleep with wake on touch
- [ ] Load images or fonts from the SD card
- [ ] Try LVGL for a real UI
- [ ] WiFi: show time (NTP) or weather

## Known bugs

- LDR (GPIO 34) always reads 0, so auto backlight does nothing. Hardware limitation, see readme.

## Done

- [x] 2026-11-23 – Project docs created (readme, CLAUDE.md, logbook, backlog)
- [x] 2026-11-23 – Decided: toolchain (Arduino CLI), library (LovyanGFX), landscape, left/right navigation, English
- [x] 2026-11-23 – Display driver confirmed: ILI9341, no color inversion
- [x] 2026-11-23 – LovyanGFX installed, `LGFX_CYD.h` with fixed display + touch config (touch calibration verified)
- [x] 2026-11-23 – Hello World, then page framework with left/right tap zones, header with page number and arrows
- [x] 2026-11-23 – Pages: Colors, Fonts, Shapes, Touch test (checked on hardware: fine)
- [x] 2026-11-23 – Page 5: light sensor reading, RGB LED sliders, auto backlight
- [x] 2026-11-23 – Plan for the ebony display written and accepted
- [x] 2026-11-23 – Link test sketch `ebony_display/` (Wi-Fi + WebSocket), built with huge_app partition, flashed
- [x] 2026-11-23 – Link test passed against ebony: > 5 min stable, ~1 Hz status/session, max frame 540 B, heap steady ~252 KB
- [x] 2026-11-23 – Parser + data model (ArduinoJson filter), serial `dump <type>`
- [x] 2026-11-23 – Live page (phases, present/target U/I, power, SoC ring, beacon meter, last message) + header connection dot
- [x] 2026-11-23 – Charge parameters page (car vs charger, kept across quick sessions)
