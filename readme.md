# ESP32-2432S028R Demo ("Cheap Yellow Display")

A first demo application for the **ESP32-2432S028R** board (2.8" resistive touch, 240×320).
Goal of the first step: a demo with no real purpose that shows fonts and colors and uses touch to switch between pages.

## Project rules

1. **Update the logbook after every work session.** Add a dated entry to [doc/logbook.md](doc/logbook.md): what was done, what was learned (pitfalls, pin findings, library quirks) and what comes next. Put the newest entry at the top.
2. **Keep the backlog current.** Ideas, tasks and known bugs go into [doc/backlog.md](doc/backlog.md). Move finished items to *Done* and add the date.
3. Keep hardware facts (pins, display driver, variant) in this README. If a fact turns out to be wrong for our board, fix it here and note the fix in the logbook.

## Hardware

| Item | Details |
|---|---|
| Board | ESP32-2432S028R (often called "Cheap Yellow Display", CYD) |
| MCU | ESP32-WROOM-32, dual core 240 MHz, 520 KB SRAM, 4 MB flash, no PSRAM |
| Display | 2.8" TFT, 240×320, **ILI9341** driver (some board revisions use **ST7789**, see Variants) |
| Touch | Resistive, **XPT2046** controller, on its **own** SPI bus |
| USB | USB serial chip (CH340 on most boards), micro-USB; some revisions also have USB-C |
| Extras | RGB LED, LDR (light sensor), speaker output, microSD slot, BOOT and RESET buttons |

### Pin map

**Display (HSPI)**

| Signal | GPIO |
|---|---|
| MOSI | 13 |
| MISO | 12 |
| SCLK | 14 |
| CS | 15 |
| DC | 2 |
| RST | – (tied to EN) |
| Backlight | 21 (HIGH = on) |

**Touch XPT2046 (separate SPI, VSPI pins remapped)**

| Signal | GPIO |
|---|---|
| CLK | 25 |
| MOSI (DIN) | 32 |
| MISO (DOUT) | 39 |
| CS | 33 |
| IRQ | 36 |

**Other peripherals**

| Peripheral | GPIO |
|---|---|
| RGB LED (active LOW) | R = 4, G = 16, B = 17 |
| LDR (analog) | 34 |
| Speaker (DAC/PWM) | 26 |
| SD card (VSPI) | CS 5, MOSI 23, MISO 19, SCK 18 |
| BOOT button | 0 |

### Variants and pitfalls

- **Display driver:** boards with only micro-USB usually have ILI9341. Boards with **micro-USB + USB-C** often have **ST7789** and need inverted colors. If colors look wrong (inverted) or the picture is garbage, check this first.
- **Touch is not on the display SPI bus.** Libraries that assume shared SPI will not work as-is. The touch needs its own `SPIClass` instance.
- **Touch calibration:** raw XPT2046 values (about 200–3800) must be mapped to screen coordinates. The mapping depends on rotation.
- **Upload problems:** if upload fails, hold **BOOT** while the upload starts. Close any serial monitor that has the COM port open.
- **Power:** the display backlight uses a lot of power. Use a good USB cable and port.
- **Light sensor (LDR, GPIO 34): not usable on our board.** It reads **0 in bright and in dark rooms** (tested 2026-11-23, with `ADC_0db`). It jumped to 17 once when touched, which was probably static discharge, not light. The circuit is known to be weak. Community fix: change resistor R15. Until then, don't rely on it (auto backlight has no effect).
- **RGB LED** is active LOW (0 = on). It is driven by PWM with `ledcAttach`/`ledcWrite` (core 3.x API), with the same 12 kHz / 9 bit settings as the backlight.

### Further board features (not used yet)

| Feature | Details |
|---|---|
| WiFi + Bluetooth | ESP32 built-in: WiFi 2.4 GHz, Bluetooth Classic + BLE |
| microSD card | VSPI: CS 5, MOSI 23, MISO 19, SCK 18 (FAT32) |
| Speaker | 2-pin connector, amplifier on GPIO 26 (DAC or PWM tones) |
| Connector CN1 | GPIO 22, GPIO 27, 3.3 V, GND (e.g. I2C sensor) |
| Connector P3 | GPIO 35 (input only), GPIO 22, GPIO 21 (= backlight, don't use) |
| Connector P1 | Serial TX (GPIO 1) / RX (GPIO 3), shared with USB serial |
| BOOT button | GPIO 0, usable as a button after boot |
| Deep sleep | wake by timer or touch IRQ (GPIO 36) |

## Our board

- Has **micro-USB + USB-C**, but the display is an **ILI9341** (ID byte 0x00), not ST7789. **No color inversion** needed. Touch calibration x 300–3900, y 3700–200 is correct. All of this was verified on 2026-11-23 and is set in `cyd_demo/LGFX_CYD.h`.
- Shows up as a USB serial port (COM7 in the first session). **The COM port number can change.** Check it each session with `arduino-cli board list`.

## Software setup

- **Toolchain:** Arduino CLI, which comes with the Arduino IDE:
  `C:\Users\uwemi\AppData\Local\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe` (version 0.34.0, not on PATH)
- **Board core:** `esp32:esp32` version 3.0.2 (already installed), FQBN `esp32:esp32:esp32`
- **Graphics + touch library:** [LovyanGFX](https://github.com/lovyan03/LovyanGFX). The display and touch setup lives in our own sketch (`LGFX_CYD.h`), so we never edit shared library files. It supports ILI9341/ST7789, the XPT2046 touch controller on its own SPI bus, many fonts and sprites.
  *Why not TFT_eSPI:* it has to be configured by editing `User_Setup.h` inside the shared library folder, which would affect other projects, and it has known issues with ESP32 core 3.x.
- Later option: [LVGL](https://lvgl.io/) for a real UI (works on top of LovyanGFX)

### Build and flash

The sketch folder name must match the `.ino` name (Arduino rule). In bash, using the full path to the CLI:

```
CLI="/c/Users/uwemi/AppData/Local/Programs/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe"
"$CLI" board list                                            # find the COM port
"$CLI" compile --fqbn esp32:esp32:esp32 cyd_demo             # build
"$CLI" upload  --fqbn esp32:esp32:esp32 -p COM7 cyd_demo     # flash (use the current port)
"$CLI" monitor -p COM7 -c baudrate=115200                    # serial monitor
```

Install the libraries once: `"$CLI" lib install LovyanGFX` and, for `ebony_display`, `"$CLI" lib install WebSockets` (ArduinoJson is already installed).

**`ebony_display` needs the big app partition** (Wi-Fi makes it larger than the default 1.25 MB):

```
F=esp32:esp32:esp32:PartitionScheme=huge_app
"$CLI" compile --fqbn $F ebony_display
"$CLI" upload  --fqbn $F -p COM7 ebony_display
```

Before the first build, copy `ebony_display/cyd_config.example.h` to `cyd_config.h` and set ebony's Wi-Fi password. `cyd_config.h` is in `.gitignore`.

**Reading serial output without the monitor** (PowerShell, resets the board via RTS):

```
$p = New-Object System.IO.Ports.SerialPort COM7,115200; $p.DtrEnable=$false; $p.RtsEnable=$true; $p.Open()
Start-Sleep -Milliseconds 100; $p.RtsEnable=$false; Start-Sleep -Seconds 10; $p.ReadExisting(); $p.Close()
```

## Display settings

- **Orientation:** landscape, **320 wide × 240 high**
- **Language** of docs and on-screen text: English

## Demo plan (step 1)

Tap the **right edge** (outer 64 px) to go to the next page and the **left edge** to go to the previous page. The pages wrap around.

1. **Colors**: HSV rainbow, R/G/B/gray ramps, 12 named color swatches
2. **Fonts**: GLCD, Font2/4/7, FreeSans/Serif/Mono, Orbitron, a script font, scaled text
3. **Shapes**: line fan, circles, arc gauge, rounded rectangles, triangles, ellipses, wide and gradient lines
4. **Touch test**: draw in the middle area, shows mapped and raw coordinates. Tap the title to clear.
5. **Light & LED**: live light sensor value with min/max and a bar, R/G/B sliders for the RGB LED, button "Auto light" (backlight follows the light sensor on all pages)

## Next project step

Use the CYD as a live display for the ccs32ebony charging sniffer (`C:\UwesTechnik\ccs32ebony-arduino-wt32eth01`), via its Wi-Fi access point and WebSocket. See [doc/plan_use_as_ebony_display.md](doc/plan_use_as_ebony_display.md).

## Repository layout

```
readme.md            this file: overview, hardware, rules
CLAUDE.md            short session rules for Claude
doc/logbook.md       session log (update after every session)
doc/backlog.md       tasks, ideas, known bugs
doc/plan_use_as_ebony_display.md   plan: CYD as live display for ccs32ebony
.gitignore           keeps cyd_config.h (password) and build output out of git
cyd_demo/            Arduino sketch: demo pages
  cyd_demo.ino
  LGFX_CYD.h         display + touch setup for LovyanGFX
ebony_display/       Arduino sketch: display for ccs32ebony (pages Live, Charge parameters, Link)
  ebony_display.ino  serial command: dump <type> prints the next frame of that type
  ebony_model.h      data types (must be in a header, see logbook 2026-11-23)
  LGFX_CYD.h         copy of cyd_demo/LGFX_CYD.h - keep both in sync
  cyd_config.example.h  template; copy to cyd_config.h (not committed)
```

Git is handled by the project owner. Claude does not run git commands in this project.
