# Plan: CYD as a display for ccs32ebony

Status: **accepted** by the owner on 2026-11-23 ("as you propose"). **Step 1 (link test) passed** on 2026-11-23: more than 5 min stable, no drops, status and session at ≈ 1 Hz, max frame 540 bytes without a session, heap ≈ 252 KB. Next: step 2.

Goal: the ESP32-2432S028R ("CYD") shows the live data of a CCS charging session captured by
[ccs32ebony](../../ccs32ebony-arduino-wt32eth01/README.md) (WT32-ETH01, `C:\UwesTechnik\ccs32ebony-arduino-wt32eth01`):
voltage, current, power, SoC, phase timing, charge parameters and charts. It is a small, always-on
display next to the charger, as an addition to the tablet (not a replacement).

## 1. What ebony already offers

From ebony's `docs/concept.md` and `docs/web-ui.md`, checked in its source on 2026-11-23:

- ebony opens a **Wi-Fi access point** (SSID `ccs32ebony`, WPA2, password set in its
  `ebony_config.h`, channel 1, up to **4 stations**), address `192.168.4.1`.
- It serves a **WebSocket** at `ws://192.168.4.1/ws` (own server in `webui.cpp`, protocol version 1).
  One JSON object per text frame, field `t` = message type:

| `t` | When | What we need from it |
|---|---|---|
| `hello` | on connect | firmware version, protocol version (we accept only 1) |
| `status` | 1 Hz | link, modem (`fw`, `tag`, `joined`), frame and decoder counters. This is also the **heartbeat**. |
| `session` | 1 Hz + on connect | full state, **idempotent** (up to ~2 KB): `phases[]` (name, start, end), `current`, `live` (tU tI pU pI soc + time of each), `cpd` (car/charger limits), `energy` (wh, ah, peakW, flowS), `hs`, `sdp`, `atten` |
| `begin` | session start | new session id, `late` flag |
| `msg` | each V2G message (up to ~60/s) | `dir`, `name`, `ok`, `rc`, `tU` `tI` `pU` `pI` `soc` |
| `event` | each SLAC/SDP event | `dir`, `name` |
| `live` | after the replay | the replay of the last 100 messages is over |
| `sniffer`, `versions` | 2 Hz / on request | sniffer status (optional for us) |

- Rules a client must follow: send `{"t":"ping"}` every 10 s (the box closes a socket after 30 s of
  silence), send masked frames (any WebSocket client library does this), and expect that the box
  **closes a client that can't keep up** (4 KB output queue per client).
- All times are box milliseconds since its boot.

**Conclusion:** the CYD can act as just one more viewer, like a tablet. **No change to the ebony
firmware is needed** for the first version.

## 2. Ways to connect, compared

| Option | ebony changes | Wiring | Pros | Cons |
|---|---|---|---|---|
| **A. Wi-Fi client of ebony's AP + WebSocket** (recommended) | none | none | uses the tested protocol; full data (snapshot + every message); tablet keeps working at the same time | needs Wi-Fi (fine: both boards are ESP32); takes 1 of the 4 AP stations; we parse JSON |
| B. ESP-NOW broadcast from ebony | new sender code in ebony | none | no AP join, low latency, no TCP | ebony changes and new protocol; ESP-NOW must share channel 1 with the AP; packets max 250 bytes |
| C. UART cable (ebony TX → CYD RX) | new serial output in ebony | 3 wires + GND | no radio | WT32-ETH01 has few free pins (Ethernet uses many); a wire near a charging inlet; ebony changes |
| D. CYD shows ebony's web page | – | – | – | impossible: no browser on an ESP32 |

**Decision proposal: option A.** If Wi-Fi proves unreliable in the field, B is the fallback.

## 3. Architecture on the CYD

```
 ebony (WT32-ETH01)                         CYD (ESP32-2432S028R)
 Wi-Fi AP 192.168.4.1  ◄── Wi-Fi STA ──►   WiFi + WebSocket client
 ws://…/ws  ── JSON frames ──────────────►  parser (ArduinoJson, filtered)
                                                │
                                                ▼
                                           data model: live values + their age,
                                           phases, cpd, energy, status,
                                           history ring for charts
                                                │
                                                ▼
                                           pages (LovyanGFX), redraw max 5 Hz,
                                           left/right tap navigation (as in the demo)
```

- **Read-only viewer.** The CYD sends only `ping` and `get`. It must **never** send `mode`,
  `readVersions` or `clearVersions`. Those change the sniffer's behaviour or go onto the powerline.
- **Wi-Fi settings** in `cyd_config.h` (SSID, password). It holds a password, so it must not be
  committed: provide `cyd_config.example.h`, as ebony does.
- **Reconnect** like the tablet UI: no `status` for 3 s → show "Box not responding". After 5 s,
  reconnect. If Wi-Fi drops, rejoin with backoff.
- **Keep up with the stream.** During CurrentDemand up to ~60 `msg`/s arrive, so parsing must be
  fast and the display must never block the receive loop. Parse each frame directly with
  ArduinoJson 7 (already installed, 7.1.0) and a **filter**, so only the needed fields are kept.
  Draw at most 5 times per second, and only the regions that changed. If the box drops the CYD
  because the CYD is too slow, the CYD reconnects and gets a fresh snapshot (idempotent), so no
  state breaks.
- **WebSocket client library:** `WebSockets` by Links2004 (Arduino library, supports ESP32 core 3.x).
  Alternative: a small own client (~200 lines), in the spirit of ebony's own server. Start with
  the library and switch only if it causes trouble.
- **Secrets:** the snapshot contains EVCCID, SessionID, NMK, NID and MACs. The CYD **does not
  store or show them**: they are left out by the JSON filter.

### Data model

- Live values `tU tI pU pI soc`, each with the box time it was last seen. **Stale after 3 s:**
  shown in grey (the same "never lie" rule as the tablet UI).
- A `msg` updates a value only if it is newer than the snapshot's value (same rule as the tablet).
- Box clock: keep `offset = boxMs - millis()` from each `status`/`session`, to compute ages and
  running phase durations.
- **Chart history ring:** one sample per second (U, I, P as int16 with 0.1 scale, SoC as uint8)
  ≈ 7 bytes/s → 1 h ≈ 25 KB of RAM. Enough for a typical DC session. A longer session keeps the
  last hour, or the resolution is halved.
- A new session (`begin`) clears the history and the phases.

## 4. Pages (320×240, landscape, left/right edge navigation)

Header bar on every page: page name, **connection dot** (green = box live, orange = Wi-Fi only,
red = no Wi-Fi), current phase. The **RGB LED** mirrors the state: blue = connected/idle,
green = CurrentDemand (charging), yellow = setup phases, red = box not responding.

1. **Live**: big present voltage, current and power (Font7 / large fonts). Target values smaller
   in orange (the same colours as the tablet: voltage blue, current aqua, power violet, SoC green,
   target orange). SoC as a ring (`fillArc`). The running phase and its duration. Last message +
   response code.
2. **Chart**: U, I, P, SoC over the session. Tap the middle to switch the range: whole session /
   last 10 min / last 2 min. Lines break at gaps > 3 s. With 320 px width, one pixel column
   = 1 s for the 2-minute view, and the min/max per column for longer views.
3. **Timing**: one bar per phase (SLAC, join, SDP, handshake, setup, CableCheck, PreCharge,
   CurrentDemand, stop) with its duration. The running phase counts up. Unreached phases are grey.
4. **Charge parameters**: car limits vs charger limits side by side (max U/I/P, min U/I, full/bulk
   SoC), the handshake result and the schema.
5. **Energy**: kWh, Ah, peak power, time with current, average power.
6. **Messages**: the last ~12 `msg`/`event` lines with relative time and direction arrow
   (car → charger / charger → car), errors in red.
7. **Box status**: box firmware, Wi-Fi RSSI, modem firmware / sniffer tag, joined, frame counters
   (`rx`, `drop`, `v2gOk`, `v2gFail`, `gaps`), number of viewers.

Order and content are open for discussion. Pages 1–3 are the core.

**Owner changes (2026-11-23):** the Live page also shows the **beacon meter** (total beacons and
beacons/s from `sniffer.sf`, on the modem clock). There is no beacon chart. Implemented so far:
1 Live, 2 Charge parameters, 3 Link (link statistics + sniffer details). The Charge parameters page keeps
the last values across sessions, because ebony empties `cpd` at each new session.

## 5. Resources

- Flash: Wi-Fi + WebSocket + ArduinoJson add about 600–700 KB to the current 420 KB → ~1.1 MB of
  the 1.25 MB default app partition. That's tight: switch to the "Huge APP (3 MB, no OTA)"
  partition scheme if needed.
- RAM (no PSRAM): Wi-Fi ~50 KB, JSON document for a 2 KB snapshot ~4–6 KB, history ring 25 KB,
  optional sprite for the chart area (e.g. 320×150×16 bit = 96 KB, or 8-bit color = 48 KB).
  This fits in the ~300 KB that are free now, but measure the heap early.
- No full-screen sprite: draw tiles and the chart area separately.

## 6. Steps

1. **Wi-Fi + WebSocket smoke test:** join ebony's AP, connect `/ws`, print every frame's `t` and
   length on serial, send `ping` every 10 s. Check that the box keeps the connection for > 5 min.
   Can be done on the bench with ebony powered and no charging session.
2. **Parser + data model:** parse `hello`/`status`/`session`/`msg`, print the live values on
   serial. Test with a bench session (Foccci + pyPLC) or the planned ebony mock box.
3. **Live page + header + LED**, with stale handling and reconnect.
4. **Timing page**, then **Chart page** with the history ring.
5. Charge parameters, Energy, Messages, Box status.
6. Field test at a charger, together with the tablet (2 viewers at the same time).

Useful on the ebony side (optional, ebony backlog): the **mock box** that replays a recorded
session over WebSocket. The CYD could then be developed without a charging session. A PC script
that serves `ws://` with recorded JSON would also do.

## 7. Open questions

**Decided 2026-11-23 (owner: "as you propose"):** option A (Wi-Fi + WebSocket), no ebony
changes for version 1, pages and order as in section 4, use on the bench and in the field, keep
the data model independent of the ebony JSON (question 4). Questions 1, 2 and 5 are answered
by these defaults and can be revisited after the field test.

Implementation notes from step 1:
- Libraries: `WebSockets` 2.7.2 (Links2004), ArduinoJson 7.1.0 (already installed).
- With Wi-Fi + WebSocket the sketch is already 1.16 MB (88 % of the default 1.25 MB app
  partition), so it is built with **`PartitionScheme=huge_app`** (3 MB app, no OTA): 36 %.
- Free heap with Wi-Fi running (not yet joined): ~256 KB.

Original questions:

1. Is the CYD meant for the **field** (at the charger, powered by a power bank) or for the bench?
   This affects power, mounting and brightness.
2. Is one of ebony's 4 AP stations free for the CYD in the field (tablet + phone + CYD)?
3. Which pages matter most? Is the order above right?
4. Should the CYD later get a **second data source**, e.g. ccs32dave or pyPLC? Then keep the data
   model independent of the ebony JSON.
5. Any wish for ebony changes later, e.g. a compact `display` message (a few fields at 2 Hz) to
   make the CYD's parsing lighter? Not needed for version 1.
