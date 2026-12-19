// CYD as display for ccs32ebony.
// Joins ebony's access point and connects ws://192.168.4.1/ws as a read-only viewer.
// Pages: 1 Live (with beacon meter), 2 Charge parameters, 3 Link, 4 Versions. Tap the left/right edge to switch pages.
// See doc/plan_use_as_ebony_display.md.
//
// Read-only rule: this sketch sends only {"t":"ping"}. Never "mode", "readVersions" or
// "clearVersions" - those change the sniffer or go onto the powerline.
//
// Serial commands: "dump <type>" prints the next received frame of that type in full
// (hello, status, session, begin, msg, event, sniffer).

#include <WiFi.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include "LGFX_CYD.h"
#include "ebony_model.h"

#if __has_include("cyd_config.h")
  #include "cyd_config.h"
#else
  #include "cyd_config.example.h"
#endif

static LGFX_CYD lcd;
static WebSocketsClient ws;

static const int SCREEN_W = 320, SCREEN_H = 240, HEADER_H = 24, NAV_ZONE = 64;
static const int PIN_LED_R = 4, PIN_LED_G = 16, PIN_LED_B = 17;   // active LOW
static const uint32_t STALE_MS = 3000;                            // same as the tablet UI
static const uint16_t HEADER_BG = lcd.color565(20, 40, 90);

// =====================================================================================
// Link statistics
// =====================================================================================
static const char* const TYPES[] = { "hello", "status", "session", "begin", "msg",
                                     "event", "live", "sniffer", "versions" };
enum { T_HELLO, T_STATUS, T_SESSION, T_BEGIN, T_MSG, T_EVENT, T_LIVE, T_SNIFFER, T_VERSIONS, NTYPES };
static uint32_t typeCount[NTYPES + 1];        // last slot = other
static uint32_t frames = 0, maxLen = 0;
static uint32_t wsConnects = 0, wsDisconnects = 0, wifiDrops = 0;
static uint32_t wsConnectedAt = 0, lastStatusAt = 0, lastPingAt = 0;
static bool     wsUp = false;
static char     boxInfo[64] = "-";
static int      dumpType = -1;                // serial "dump <type>"

static int typeOf(const char* text)
{
  const char* p = strstr(text, "\"t\":\"");
  if (!p) return NTYPES;
  p += 5;
  for (int i = 0; i < NTYPES; i++) {
    size_t n = strlen(TYPES[i]);
    if (strncmp(p, TYPES[i], n) == 0 && p[n] == '"') return i;
  }
  return NTYPES;
}

static bool boxAlive() { return wsUp && millis() - lastStatusAt < STALE_MS; }

// =====================================================================================
// Data model (only what the pages need; no identifiers or keys)
// =====================================================================================

// --- Beacons, from the sniffer status frame (sniffer.sf), modem clock: seq = 250 ms ---
static const int BRING = 12;
static BeaconSample bring[BRING];
static int      bringCount = 0;
static bool     sfValid = false;
static char     sfState[16] = "-";
static uint32_t sfBeacon = 0, sfSeq = 0, sfDropped = 0, sfRestarts = 0, sfMissed = 0;
static uint32_t sfAt = 0;                     // millis() of the last valid sf
static float    beaconRate = 0, sofRate = 0, sackRate = 0;
static int      snifferMode = -1;
// --- Multi-network / modulation (status-frame layout 10, firmware v243+) ---
static uint32_t sfNetN = 0;                   // networks heard in the last second (w7 netCount)
static bool     sfNetWarn = false;            // two or more networks present (unreliable sniffing)
static bool     sfHasMod = false;             // modulation tail present (layout 10)
static uint32_t sfNego = 0;                   // SOFs on a tone map the sniffer cannot decode
// --- Modem identity (from the "status" message, modem.*) ---
static bool     modemKnown = false;
static char     modemVer[48] = "-";           // modem VS_SW_VER string
static char     modemTag[24] = "-";           // sniffer build tag, e.g. 261219-V249-0844
static char     modemFw[12]  = "-";           // sniffer | stock | unknown


static void addBeaconSample(uint32_t seq, uint32_t beacon, uint32_t sof, uint32_t sack)
{
  if (bringCount > 0 && seq < bring[bringCount - 1].seq) bringCount = 0;   // modem restarted
  if (bringCount > 0 && seq == bring[bringCount - 1].seq) return;          // same frame again
  if (bringCount == BRING) {
    memmove(bring, bring + 1, sizeof(bring[0]) * (BRING - 1));
    bringCount--;
  }
  bring[bringCount++] = { seq, beacon, sof, sack };

  // rate over the last ~2 s of modem time (8 frames of 250 ms)
  const BeaconSample& n = bring[bringCount - 1];
  int o = bringCount - 1;
  while (o > 0 && n.seq - bring[o - 1].seq <= 8) o--;
  uint32_t dseq = n.seq - bring[o].seq;
  if (dseq > 0) {
    float dt = dseq * 0.25f;
    beaconRate = (n.beacon - bring[o].beacon) / dt;
    sofRate    = (n.sof    - bring[o].sof)    / dt;
    sackRate   = (n.sack   - bring[o].sack)   / dt;
  }
}

// --- Session snapshot ---
static const char* const PHASES[] = { "SLAC", "join", "SDP", "handshake", "setup",
                                      "CableCheck", "PreCharge", "CurrentDemand", "stop" };
static uint32_t sessId = 0, sessStart = 0;
static bool     sessLate = false;
static int      sessPhase = -1;
static int      hsResult = -1, hsSchema = -1;
static CpdReq   cpdReq;
static CpdRes   cpdRes;
static uint32_t cpdSession = 0;               // session the cpd values come from (0 = none yet)
static uint32_t sessionAt = 0;

static uint32_t beginCount = 0;

// --- Live values and phases ---
static const int NPH = 9;
static LiveVal  liveTU, liveTI, livePU, livePI, liveSoc;
static char     lastMsg[32] = "";
static uint32_t lastMsgMs = 0;
static int      lastRc = -1;
static uint32_t phStart[NPH], phEnd[NPH];

// Box clock (ms since ebony booted), taken from session/sniffer messages (not from replayed msgs)
static uint32_t boxMsRef = 0, boxMsAt = 0;
static uint32_t boxNow() { return boxMsRef ? boxMsRef + (millis() - boxMsAt) : 0; }
static bool liveFresh(const LiveVal& v) { return v.has && boxNow() - v.ms < STALE_MS; }

static void updateLive(LiveVal& lv, JsonVariantConst v, uint32_t ms)
{
  if (v.isNull() || ms < lv.ms) return;     // a value only wins if it is newer
  lv.has = true;
  lv.v = v.as<float>();
  lv.ms = ms;
}

// dirty flags for redraw
static bool dirtyCpd = true;

static Opt optOf(JsonVariantConst v)
{
  Opt o;
  if (!v.isNull()) { o.has = true; o.v = v.as<float>(); }
  return o;
}

static JsonDocument filterDoc;

static void buildFilter()
{
  filterDoc["t"] = true;
  filterDoc["fw"] = true; filterDoc["ver"] = true; filterDoc["proto"] = true;
  JsonObject sf = filterDoc["sf"].to<JsonObject>();
  for (const char* k : { "state", "seq", "beacon", "sof", "sack", "dropped", "restarts", "missed",
                         "netN", "netWarn" }) sf[k] = true;
  sf["mod"]["nego"] = true;                    // layout-10 modulation tail (undecodable-link SOFs)
  JsonObject fm = filterDoc["modem"].to<JsonObject>();   // modem identity, from the "status" message
  for (const char* k : { "ver", "tag", "fw" }) fm[k] = true;
  filterDoc["mode"]["m"] = true;
  filterDoc["id"] = true; filterDoc["start"] = true; filterDoc["late"] = true; filterDoc["current"] = true;
  filterDoc["hs"]["result"] = true; filterDoc["hs"]["schema"] = true;
  filterDoc["cpd"] = true;                    // req + res, no identifiers in there
  filterDoc["ms"] = true;
  filterDoc["live"] = true;                   // tU tI pU pI soc + their times, msg, rc
  filterDoc["phases"][0]["start"] = true;     // [0] = applies to every element
  filterDoc["phases"][0]["end"] = true;
  for (const char* k : { "name", "rc", "tU", "tI", "pU", "pI", "soc" }) filterDoc[k] = true;   // msg
}

static void parseFrame(int type, const uint8_t* payload, size_t length)
{
  if (type != T_HELLO && type != T_STATUS && type != T_SESSION && type != T_SNIFFER && type != T_BEGIN &&
      type != T_MSG) return;

  JsonDocument doc;
  DeserializationError e = deserializeJson(doc, payload, length, DeserializationOption::Filter(filterDoc));
  if (e) {
    Serial.printf("[json] %s error: %s\n", TYPES[type], e.c_str());
    return;
  }

  if (type == T_HELLO) {
    snprintf(boxInfo, sizeof(boxInfo), "%s %s, proto %d",
             doc["fw"] | "?", doc["ver"] | "?", doc["proto"] | 0);
    if ((doc["proto"] | 0) != 1) Serial.println("[ws] WARNING: unknown protocol version");
    return;
  }

  if (type == T_STATUS) {                      // box/modem status; carries the modem identity
    JsonObjectConst m = doc["modem"];
    modemKnown = !m.isNull() && !m["ver"].isNull();
    if (modemKnown) {
      strlcpy(modemVer, m["ver"] | "-", sizeof(modemVer));
      strlcpy(modemTag, m["tag"] | "-", sizeof(modemTag));
      strlcpy(modemFw,  m["fw"]  | "-", sizeof(modemFw));
    }
    return;
  }

  if (type == T_MSG) {                        // one V2G message: values follow at once
    uint32_t ms = doc["ms"] | 0;
    updateLive(liveTU, doc["tU"], ms);
    updateLive(liveTI, doc["tI"], ms);
    updateLive(livePU, doc["pU"], ms);
    updateLive(livePI, doc["pI"], ms);
    updateLive(liveSoc, doc["soc"], ms);
    if (ms >= lastMsgMs) {
      strlcpy(lastMsg, doc["name"] | "", sizeof(lastMsg));
      lastMsgMs = ms;
      lastRc = doc["rc"] | -1;
    }
    return;
  }

  if ((type == T_SESSION || type == T_SNIFFER) && !doc["ms"].isNull()) {
    boxMsRef = doc["ms"];                     // current box time
    boxMsAt = millis();
  }

  if (type == T_SNIFFER) {
    snifferMode = doc["mode"]["m"] | -1;
    JsonObjectConst sf = doc["sf"];
    if (sf.isNull()) {
      strlcpy(sfState, "no sf", sizeof(sfState));
      sfValid = false;
    } else {
      strlcpy(sfState, sf["state"] | "?", sizeof(sfState));
      sfRestarts = sf["restarts"] | 0;
      sfMissed   = sf["missed"] | 0;
      sfNetN     = sf["netN"] | 0;
      sfNetWarn  = sf["netWarn"] | false;
      JsonObjectConst mod = sf["mod"];
      sfHasMod   = !mod.isNull();
      sfNego     = mod["nego"] | 0;
      if (!sf["seq"].isNull()) {
        sfValid   = true;
        sfSeq     = sf["seq"];
        sfBeacon  = sf["beacon"];
        sfDropped = sf["dropped"] | 0;
        sfAt      = millis();
        addBeaconSample(sfSeq, sfBeacon, sf["sof"] | 0, sf["sack"] | 0);
      }
    }
    return;
  }

  if (type == T_BEGIN) {                      // keep the old cpd; it is marked as "from session N"
    beginCount++;
    dirtyCpd = true;
    return;
  }

  // session snapshot (idempotent)
  sessionAt = millis();
  sessId    = doc["id"] | 0;
  sessStart = doc["start"] | 0;
  sessLate  = doc["late"] | false;
  sessPhase = doc["current"] | -1;

  JsonArrayConst ph = doc["phases"];
  for (int i = 0; i < NPH; i++) {
    phStart[i] = ph[i]["start"] | 0;
    phEnd[i]   = ph[i]["end"] | 0;
  }
  JsonObjectConst lv = doc["live"];
  updateLive(liveTU,  lv["tU"],  lv["tUMs"]  | 0);
  updateLive(liveTI,  lv["tI"],  lv["tIMs"]  | 0);
  updateLive(livePU,  lv["pU"],  lv["pUMs"]  | 0);
  updateLive(livePI,  lv["pI"],  lv["pIMs"]  | 0);
  updateLive(liveSoc, lv["soc"], lv["socMs"] | 0);
  uint32_t mms = lv["msgMs"] | 0;
  if (mms > lastMsgMs) {
    strlcpy(lastMsg, lv["msg"] | "", sizeof(lastMsg));
    lastMsgMs = mms;
    lastRc = lv["rc"] | -1;
  }
  // Quick sessions restart every few seconds, and ebony empties cpd at each new session.
  // Keep the last values until new ones arrive; the page marks them with their session.
  if (!doc["hs"]["result"].isNull()) {
    hsResult = doc["hs"]["result"];
    hsSchema = doc["hs"]["schema"] | -1;
  }
  JsonObjectConst rq = doc["cpd"]["req"];
  JsonObjectConst rs = doc["cpd"]["res"];
  if (rq.isNull() && rs.isNull()) { dirtyCpd = true; return; }
  cpdSession = sessId;

  cpdReq = CpdReq();
  if (!rq.isNull()) {
    cpdReq.present = true;
    cpdReq.mode    = rq["mode"] | -1;
    cpdReq.ready   = rq["ready"] | false;
    cpdReq.err     = rq["err"] | -1;
    cpdReq.soc     = rq["soc"] | -1;
    cpdReq.fullSoc = rq["fullSoc"] | -1;
    cpdReq.bulkSoc = rq["bulkSoc"] | -1;
    cpdReq.maxU    = optOf(rq["maxU"]);
    cpdReq.maxI    = optOf(rq["maxI"]);
  }
  cpdRes = CpdRes();
  if (!rs.isNull()) {
    cpdRes.present    = true;
    cpdRes.rc         = rs["rc"] | -1;
    cpdRes.processing = rs["processing"] | -1;
    cpdRes.maxU = optOf(rs["maxU"]);
    cpdRes.maxI = optOf(rs["maxI"]);
    cpdRes.minU = optOf(rs["minU"]);
    cpdRes.minI = optOf(rs["minI"]);
    cpdRes.maxP = optOf(rs["maxP"]);
  }
  dirtyCpd = true;
}

// =====================================================================================
// WebSocket
// =====================================================================================
static void onWsEvent(WStype_t type, uint8_t* payload, size_t length)
{
  switch (type) {
    case WStype_CONNECTED:
      wsUp = true;
      wsConnects++;
      wsConnectedAt = lastStatusAt = millis();
      Serial.printf("[ws] connected to %s\n", (const char*)payload);
      break;

    case WStype_DISCONNECTED:
      if (wsUp) {                       // only log real drops, not every failed retry
        wsDisconnects++;
        Serial.println("[ws] disconnected");
      }
      wsUp = false;
      break;

    case WStype_TEXT: {
      frames++;
      if (length > maxLen) maxLen = length;
      int t = typeOf((const char*)payload);
      typeCount[t]++;
      if (t == T_STATUS || t == T_SESSION) lastStatusAt = millis();   // heartbeat
      if (t == dumpType) {
        Serial.printf("[dump] %.*s\n", (int)length, (const char*)payload);
        dumpType = -1;
      }
      parseFrame(t, payload, length);
      break;
    }

    default:
      break;
  }
}

// =====================================================================================
// Drawing helpers
// =====================================================================================
static void text(const char* s, int x, int y, const lgfx::IFont* font, uint16_t color,
                 textdatum_t datum = top_left, int pad = 0)
{
  lcd.setFont(font);
  lcd.setTextDatum(datum);
  lcd.setTextColor(color, TFT_BLACK);
  lcd.setTextPadding(pad);
  lcd.drawString(s, x, y);
  lcd.setTextPadding(0);
}

static void drawHeader(int page, int count, const char* title)
{
  lcd.fillRect(0, 0, SCREEN_W, HEADER_H, HEADER_BG);
  lcd.setFont(&fonts::Font2);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextDatum(middle_left);
  lcd.drawString("<", 8, HEADER_H / 2);
  lcd.setTextDatum(middle_right);
  lcd.drawString(">", SCREEN_W - 8, HEADER_H / 2);
  char buf[40];
  snprintf(buf, sizeof(buf), "%d/%d  %s", page + 1, count, title);
  lcd.setTextDatum(middle_center);
  lcd.drawString(buf, SCREEN_W / 2, HEADER_H / 2);
}

// connection dot in the header: green = box live, red = box silent, orange = Wi-Fi only, grey = no Wi-Fi
static void drawConnDot()
{
  uint16_t c = boxAlive() ? TFT_GREEN
             : wsUp ? TFT_RED
             : WiFi.status() == WL_CONNECTED ? TFT_ORANGE : TFT_DARKGREY;
  lcd.fillCircle(SCREEN_W - 34, HEADER_H / 2, 5, c);
}

static void setLed(bool r, bool g, bool b)
{
  digitalWrite(PIN_LED_R, r ? LOW : HIGH);
  digitalWrite(PIN_LED_G, g ? LOW : HIGH);
  digitalWrite(PIN_LED_B, b ? LOW : HIGH);
}

static void fmtOpt(char* buf, size_t n, const Opt& o, const char* unit, int decimals = 1)
{
  if (o.has) snprintf(buf, n, "%.*f %s", decimals, o.v, unit);
  else       strlcpy(buf, "-", n);
}

static void fmtInt(char* buf, size_t n, int v, const char* unit = "")
{
  if (v >= 0) snprintf(buf, n, "%d%s", v, unit);
  else        strlcpy(buf, "-", n);
}

// Redraw a text only if its content or colour changed (no flicker at 5 Hz)
// Each slot remembers the width it drew last time, and the redraw clears at least that much.
// So a shorter text never leaves the tail of a longer one behind.
struct TextSlot { char s[48]; uint16_t color; int16_t w; };
static const int NSLOTS = 16;
static TextSlot slots[NSLOTS];
static void resetSlots() { for (auto& s : slots) { s.s[0] = 1; s.s[1] = 0; s.color = 0; s.w = 0; } }

static void textCached(int slot, const char* s, int x, int y, const lgfx::IFont* font, uint16_t color,
                       textdatum_t datum, int pad)
{
  TextSlot& t = slots[slot];
  if (t.color == color && strcmp(t.s, s) == 0) return;
  lcd.setFont(font);
  int w = lcd.textWidth(s);
  text(s, x, y, font, color, datum, max(pad, (int)t.w));
  strlcpy(t.s, s, sizeof(t.s));
  t.color = color;
  t.w = w;
}

// =====================================================================================
// Page: Live
// =====================================================================================
static const uint16_t COL_U      = lcd.color565(90, 160, 255);   // voltage blue (as tablet UI)
static const uint16_t COL_I      = lcd.color565(0, 220, 210);    // current aqua
static const uint16_t COL_P      = lcd.color565(190, 120, 255);  // power violet
static const uint16_t COL_SOC    = lcd.color565(60, 210, 90);    // SoC green
static const uint16_t COL_TARGET = TFT_ORANGE;                   // target values always orange

static const char* const PH_SHORT[NPH] = { "SLAC", "join", "SDP", "HS", "setup", "Cable", "Pre", "CD", "stop" };
static const int SOC_CX = 262, SOC_CY = 182, SOC_R0 = 30, SOC_R1 = 42;
static uint32_t liveStripKey = 0xFFFFFFFF;
static int      liveSocDrawn = -2;

static void pageLiveStatic()
{
  resetSlots();
  liveStripKey = 0xFFFFFFFF;
  liveSocDrawn = -2;
  text("Present (charger)", 6, 68, &fonts::Font0, TFT_LIGHTGREY);
  text("Target (car)", 170, 68, &fonts::Font0, COL_TARGET);
  text("Power (present)", 6, 146, &fonts::Font0, TFT_LIGHTGREY);
  text("SoC", SOC_CX, SOC_CY - SOC_R1 - 10, &fonts::Font0, TFT_LIGHTGREY, top_center);
}

static void fmtDur(char* buf, size_t n, uint32_t ms)
{
  uint32_t s = ms / 1000;
  snprintf(buf, n, "%lu:%02lu.%lu", s / 60, s % 60, (ms % 1000) / 100);
}

static void drawPhaseStrip(bool silent)
{
  // state per phase: 0 not reached, 1 done, 2 running, 3 stopped here
  uint32_t key = 0;
  uint8_t st[NPH];
  for (int i = 0; i < NPH; i++) {
    if (phStart[i] == 0)                    st[i] = 0;
    else if (i == sessPhase && phEnd[i] == 0) st[i] = silent ? 3 : 2;
    else                                    st[i] = 1;
    key = key * 4 + st[i];
  }
  key ^= sessId << 20;
  if (key == liveStripKey) return;
  liveStripKey = key;

  const int w = 35, x0 = 2, y = 28, h = 16;
  for (int i = 0; i < NPH; i++) {
    uint16_t bg = st[i] == 2 ? TFT_GREENYELLOW : st[i] == 3 ? TFT_RED : st[i] == 1 ? TFT_DARKGREEN
                                                                                   : lcd.color565(40, 40, 40);
    uint16_t fg = st[i] == 2 ? TFT_BLACK : st[i] == 0 ? TFT_DARKGREY : TFT_WHITE;
    lcd.fillRect(x0 + i * w, y, w - 2, h, bg);
    lcd.setFont(&fonts::Font0);
    lcd.setTextDatum(middle_center);
    lcd.setTextColor(fg);
    lcd.drawString(PH_SHORT[i], x0 + i * w + (w - 2) / 2, y + h / 2);
  }
}

static void fmtLive(char* buf, size_t n, const LiveVal& v, const char* unit)
{
  if (v.has) snprintf(buf, n, "%.1f %s", v.v, unit);
  else       strlcpy(buf, "- " , n), strlcat(buf, unit, n);
}

static void pageLiveUpdate()
{
  char buf[48], d[16];
  uint32_t now = boxNow();
  bool haveMsg = lastMsgMs != 0;
  bool silent = haveMsg && now - lastMsgMs > 10000;     // as the tablet: 10 s without V2G

  drawPhaseStrip(silent);

  // phase line: running phase and its duration
  if (sessionAt == 0) strlcpy(buf, "waiting for data", sizeof(buf));
  else if (sessPhase < 0 || sessPhase >= NPH) strlcpy(buf, "idle", sizeof(buf));
  else {
    uint32_t start = phStart[sessPhase];
    uint32_t end = phEnd[sessPhase] ? phEnd[sessPhase] : (silent ? lastMsgMs : now);
    fmtDur(d, sizeof(d), start && end > start ? end - start : 0);
    if (silent) snprintf(buf, sizeof(buf), "%s: %s %s", sessPhase == NPH - 1 ? "Finished" : "Stopped",
                         PHASES[sessPhase], d);
    else        snprintf(buf, sizeof(buf), "%s  %s", PHASES[sessPhase], d);
  }
  textCached(0, buf, 6, 48, &fonts::Font2, silent ? TFT_ORANGE : TFT_WHITE, top_left, 220);
  snprintf(buf, sizeof(buf), "#%lu%s", (unsigned long)sessId, sessLate ? " late" : "");
  textCached(1, buf, SCREEN_W - 6, 48, &fonts::Font2, TFT_LIGHTGREY, top_right, 80);

  // present and target U / I
  fmtLive(buf, sizeof(buf), livePU, "V");
  textCached(2, buf, 6, 80, &fonts::FreeSansBold18pt7b, liveFresh(livePU) ? COL_U : TFT_DARKGREY, top_left, 158);
  fmtLive(buf, sizeof(buf), livePI, "A");
  textCached(3, buf, 6, 112, &fonts::FreeSansBold18pt7b, liveFresh(livePI) ? COL_I : TFT_DARKGREY, top_left, 158);
  fmtLive(buf, sizeof(buf), liveTU, "V");
  textCached(4, buf, 170, 80, &fonts::FreeSansBold18pt7b, liveFresh(liveTU) ? COL_TARGET : TFT_DARKGREY, top_left, 148);
  fmtLive(buf, sizeof(buf), liveTI, "A");
  textCached(5, buf, 170, 112, &fonts::FreeSansBold18pt7b, liveFresh(liveTI) ? COL_TARGET : TFT_DARKGREY, top_left, 148);

  // power, computed from present U * I
  bool pFresh = liveFresh(livePU) && liveFresh(livePI);
  if (livePU.has && livePI.has) snprintf(buf, sizeof(buf), "%.1f kW", livePU.v * livePI.v / 1000);
  else strlcpy(buf, "- kW", sizeof(buf));
  textCached(6, buf, 6, 160, &fonts::FreeSansBold18pt7b, pFresh ? COL_P : TFT_DARKGREY, top_left, 200);
  if (liveTU.has && liveTI.has) snprintf(buf, sizeof(buf), "target %.1f kW", liveTU.v * liveTI.v / 1000);
  else strlcpy(buf, "target -", sizeof(buf));
  textCached(7, buf, 6, 194, &fonts::Font2, liveFresh(liveTU) && liveFresh(liveTI) ? COL_TARGET : TFT_DARKGREY,
             top_left, 200);

  // SoC ring
  int soc = liveSoc.has ? constrain((int)liveSoc.v, 0, 100) : -1;
  bool socFresh = liveFresh(liveSoc);
  int socKey = soc * 2 + (socFresh ? 1 : 0);
  if (socKey != liveSocDrawn) {
    liveSocDrawn = socKey;
    uint16_t c = socFresh ? COL_SOC : TFT_DARKGREY;
    lcd.fillArc(SOC_CX, SOC_CY, SOC_R0, SOC_R1, 0, 360, lcd.color565(40, 40, 40));
    if (soc > 0) lcd.fillArc(SOC_CX, SOC_CY, SOC_R0, SOC_R1, 270, 270 + soc * 3.6f, c);
    lcd.fillCircle(SOC_CX, SOC_CY, SOC_R0 - 1, TFT_BLACK);
    if (soc >= 0) snprintf(buf, sizeof(buf), "%d%%", soc); else strlcpy(buf, "-", sizeof(buf));
    text(buf, SOC_CX, SOC_CY, &fonts::Font4, socFresh ? TFT_WHITE : TFT_DARKGREY, middle_center);
  }

  // beacon meter (sniffer status frame, modem clock)
  bool bFresh = sfValid && millis() - sfAt < STALE_MS;
  if (sfValid) snprintf(buf, sizeof(buf), "Beacons %lu   %.1f /s", (unsigned long)sfBeacon, beaconRate);
  else         snprintf(buf, sizeof(buf), "Beacons -  (sf %s)", sfState);
  textCached(9, buf, 6, 210, &fonts::Font2, bFresh ? TFT_SKYBLUE : TFT_DARKGREY, top_left, 206);

  // multi-network / undecodable-link warning badge (status-frame layout 10)
  if (bFresh && sfNetWarn)              snprintf(buf, sizeof(buf), "%lu networks!", (unsigned long)sfNetN);
  else if (bFresh && sfHasMod && sfNego) strlcpy(buf, "undecodable!", sizeof(buf));
  else                                  buf[0] = 0;
  textCached(10, buf, SCREEN_W - 6, 210, &fonts::Font2, TFT_RED, top_right, 108);

  // last message
  if (haveMsg) {
    uint32_t age = now - lastMsgMs;
    if (lastRc >= 0) snprintf(buf, sizeof(buf), "%s rc %d, %lu.%lu s ago", lastMsg, lastRc, age / 1000, (age % 1000) / 100);
    else             snprintf(buf, sizeof(buf), "%s, %lu.%lu s ago", lastMsg, age / 1000, (age % 1000) / 100);
  } else strlcpy(buf, "no V2G message yet", sizeof(buf));
  textCached(8, buf, 6, 226, &fonts::Font0, lastRc > 0 ? TFT_RED : TFT_LIGHTGREY, top_left, 308);
}

// Sniffer status frame details (shown on the Link page)
static void drawSnifferDetails(int y)
{
  bool fresh = sfValid && millis() - sfAt < STALE_MS;
  char buf[64];
  snprintf(buf, sizeof(buf), "SOF/s %.0f  SACK/s %.0f  dropped %lu  missed %lu",
           sofRate, sackRate, (unsigned long)sfDropped, (unsigned long)sfMissed);
  text(buf, 6, y, &fonts::Font0, fresh ? TFT_LIGHTGREY : TFT_DARKGREY, top_left, 308);

  static const char* const MODES[] = { "passive", "ping-pong", "self car", "self charger" };
  uint32_t up = sfSeq / 4;
  snprintf(buf, sizeof(buf), "sf %s, modem up %lu:%02lu:%02lu, restarts %lu, %s",
           sfState, up / 3600, (up / 60) % 60, up % 60, (unsigned long)sfRestarts,
           snifferMode >= 0 && snifferMode <= 3 ? MODES[snifferMode] : "mode ?");
  text(buf, 6, y + 12, &fonts::Font0, sfValid ? TFT_LIGHTGREY : TFT_ORANGE, top_left, 308);

  // networks heard + undecodable links (status-frame layout 10)
  char tail[32] = "";
  if (sfHasMod && sfNego > 0) snprintf(tail, sizeof(tail), "  undecodable link! (%lu)", (unsigned long)sfNego);
  snprintf(buf, sizeof(buf), "networks heard %lu%s%s", (unsigned long)sfNetN,
           sfNetWarn ? " - TWO OR MORE, readings unreliable" : "", tail);
  text(buf, 6, y + 24, &fonts::Font0, !fresh ? TFT_DARKGREY : (sfNetWarn || (sfHasMod && sfNego > 0)) ? TFT_RED : TFT_LIGHTGREY,
       top_left, 308);
}

// =====================================================================================
// Page: Charge parameters
// =====================================================================================
static const int CP_LABEL_X = 6, CP_CAR_X = 205, CP_EVSE_X = 314, CP_Y0 = 50, CP_DY = 17;

static void pageCpdStatic()
{
  text("Car (request)", CP_CAR_X, CP_Y0, &fonts::Font2, TFT_ORANGE, top_right);
  text("Charger (resp.)", CP_EVSE_X, CP_Y0, &fonts::Font2, TFT_CYAN, top_right);
  lcd.drawFastHLine(0, CP_Y0 + CP_DY, SCREEN_W, TFT_DARKGREY);
}

static void cpdRow(int row, const char* label, const char* car, const char* evse, uint16_t color)
{
  int y = CP_Y0 + CP_DY * (row + 1) + 3;
  text(label, CP_LABEL_X, y, &fonts::Font2, TFT_LIGHTGREY);
  text(car,  CP_CAR_X,  y, &fonts::Font2, color, top_right, 90);
  text(evse, CP_EVSE_X, y, &fonts::Font2, color, top_right, 100);
}

static void pageCpdUpdate()
{
  char a[24], b[24], buf[64];
  bool fresh = millis() - sessionAt < STALE_MS;
  bool current = fresh && cpdSession != 0 && cpdSession == sessId;   // values of the running session
  uint16_t c = current ? TFT_WHITE : TFT_DARKGREY;

  if (sessionAt == 0) strlcpy(buf, "no session data yet", sizeof(buf));
  else snprintf(buf, sizeof(buf), "Session %lu%s - %s", (unsigned long)sessId, sessLate ? " (late)" : "",
                sessPhase >= 0 && sessPhase < 9 ? PHASES[sessPhase] : "idle");
  text(buf, 6, 30, &fonts::Font2, fresh ? TFT_WHITE : TFT_DARKGREY, top_left, 200);
  if (cpdSession == 0)    strlcpy(buf, "", sizeof(buf));
  else if (current)       strlcpy(buf, "current", sizeof(buf));
  else                    snprintf(buf, sizeof(buf), "from session %lu", (unsigned long)cpdSession);
  text(buf, SCREEN_W - 6, 30, &fonts::Font2, current ? TFT_GREEN : TFT_DARKGREY, top_right, 110);

  fmtOpt(a, sizeof(a), cpdReq.maxU, "V"); fmtOpt(b, sizeof(b), cpdRes.maxU, "V");
  cpdRow(0, "Max voltage", a, b, c);
  fmtOpt(a, sizeof(a), cpdReq.maxI, "A"); fmtOpt(b, sizeof(b), cpdRes.maxI, "A");
  cpdRow(1, "Max current", a, b, c);
  Opt carP;
  if (cpdReq.maxU.has && cpdReq.maxI.has) { carP.has = true; carP.v = cpdReq.maxU.v * cpdReq.maxI.v / 1000; }
  Opt evseP = cpdRes.maxP; if (evseP.has) evseP.v /= 1000;
  fmtOpt(a, sizeof(a), carP, "kW"); fmtOpt(b, sizeof(b), evseP, "kW");
  cpdRow(2, "Max power", a, b, c);
  fmtOpt(b, sizeof(b), cpdRes.minU, "V");
  cpdRow(3, "Min voltage", "", b, c);
  fmtOpt(b, sizeof(b), cpdRes.minI, "A");
  cpdRow(4, "Min current", "", b, c);
  fmtInt(a, sizeof(a), cpdReq.soc, " %");
  cpdRow(5, "SoC", a, "", c);
  if (cpdReq.fullSoc >= 0 || cpdReq.bulkSoc >= 0) {
    char f[8], k[8];
    fmtInt(f, sizeof(f), cpdReq.fullSoc); fmtInt(k, sizeof(k), cpdReq.bulkSoc);
    snprintf(a, sizeof(a), "%s / %s %%", f, k);
  } else strlcpy(a, "-", sizeof(a));
  cpdRow(6, "Full / bulk SoC", a, "", c);
  strlcpy(a, cpdReq.present ? (cpdReq.ready ? "ready" : "not ready") : "-", sizeof(a));
  strlcpy(b, cpdRes.processing == 0 ? "finished" : cpdRes.processing == 1 ? "ongoing" : "-", sizeof(b));
  cpdRow(7, "State", a, b, c);
  fmtInt(a, sizeof(a), cpdReq.err); fmtInt(b, sizeof(b), cpdRes.rc);
  cpdRow(8, "Error / resp. code", a, b,
         current && (cpdReq.err > 0 || cpdRes.rc > 0) ? TFT_RED : c);

  static const char* const SCHEMA_RESULT[] = { "OK", "OK minor dev.", "failed" };
  // DIN 70121 EVRequestedEnergyTransferType
  static const char* const ENERGY_MODE[] = { "AC 1-phase", "AC 3-phase", "DC core", "DC extended",
                                             "DC combo core", "DC unique" };
  if (hsResult >= 0) snprintf(buf, sizeof(buf), "Handshake %s, schema %d   Mode: %s",
                              hsResult <= 2 ? SCHEMA_RESULT[hsResult] : "?", hsSchema,
                              cpdReq.mode >= 0 && cpdReq.mode <= 5 ? ENERGY_MODE[cpdReq.mode] : "-");
  else strlcpy(buf, "Handshake: -", sizeof(buf));
  text(buf, 6, SCREEN_H - 12, &fonts::Font0, c, top_left, 308);
}

// =====================================================================================
// Page: Link
// =====================================================================================
static void linkLine(int y, const char* label, const char* value, uint16_t color = TFT_WHITE)
{
  text(label, 6, y, &fonts::Font2, TFT_LIGHTGREY);
  text(value, 86, y, &fonts::Font2, color, top_left, 230);
}

static void pageLinkUpdate()
{
  char buf[64];
  bool wifi = WiFi.status() == WL_CONNECTED;
  bool alive = boxAlive();

  if (wifi) snprintf(buf, sizeof(buf), "connected, RSSI %d dBm", WiFi.RSSI());
  else      snprintf(buf, sizeof(buf), "connecting to %s ...", EBONY_WIFI_SSID);
  linkLine(30, "Wi-Fi", buf, wifi ? TFT_GREEN : TFT_ORANGE);

  if (!wsUp)       snprintf(buf, sizeof(buf), "not connected");
  else if (!alive) snprintf(buf, sizeof(buf), "Box not responding (%lus)", (millis() - lastStatusAt) / 1000);
  else {
    uint32_t s = (millis() - wsConnectedAt) / 1000;
    snprintf(buf, sizeof(buf), "live for %lu:%02lu:%02lu", s / 3600, (s / 60) % 60, s % 60);
  }
  linkLine(48, "Box", buf, alive ? TFT_GREEN : (wsUp ? TFT_RED : TFT_ORANGE));
  snprintf(buf, sizeof(buf), "%lu connects, %lu drops, Wi-Fi drops %lu", wsConnects, wsDisconnects, wifiDrops);
  linkLine(66, "Links", buf);

  static uint32_t lastFrames = 0, lastT = 0;
  uint32_t dt = millis() - lastT;
  float rate = dt ? (frames - lastFrames) * 1000.0f / dt : 0;
  lastFrames = frames; lastT = millis();
  snprintf(buf, sizeof(buf), "%lu (%.1f/s), max %lu B", frames, rate, maxLen);
  linkLine(84, "Frames", buf);

  for (int i = 0; i <= NTYPES; i++) {
    snprintf(buf, sizeof(buf), "%-8s %7lu", i < NTYPES ? TYPES[i] : "other", typeCount[i]);
    text(buf, 6 + (i % 2) * 160, 128 + (i / 2) * 12, &fonts::Font0, typeCount[i] ? TFT_CYAN : TFT_DARKGREY);
  }
  drawSnifferDetails(190);
  snprintf(buf, sizeof(buf), "heap %lu B free, up %lus", (unsigned long)ESP.getFreeHeap(), millis() / 1000);
  text(buf, 6, 228, &fonts::Font0, TFT_DARKGREY, top_left, 200);
}

// =====================================================================================
// Page: Versions
// =====================================================================================
static void pageVersionsUpdate()
{
  bool fresh = boxAlive();
  uint16_t dim = fresh ? TFT_WHITE : TFT_DARKGREY;

  linkLine(40, "Box", boxInfo, dim);          // ebony box firmware (from the hello message)

  if (!modemKnown) {
    linkLine(80, "Modem", wsUp ? "waiting for status ..." : "no link", TFT_ORANGE);
  } else {
    const char *fwName = strcmp(modemFw, "sniffer") == 0 ? "sniffer firmware"
                       : strcmp(modemFw, "stock") == 0   ? "stock firmware"
                                                         : "firmware ?";
    linkLine(80, "Modem", fwName, strcmp(modemFw, "sniffer") == 0 ? (fresh ? TFT_GREEN : TFT_DARKGREY) : TFT_ORANGE);
    linkLine(104, "Build", modemTag, dim);    // e.g. 261219-V249-0844
    text("Version string", 6, 132, &fonts::Font0, TFT_LIGHTGREY, top_left, 120);
    text(modemVer, 6, 146, &fonts::Font0, dim, top_left, 308);
  }

  // Source code. Full URLs (too wide for 320 px, so the shared prefix is shown once):
  //   https://github.com/uhi22/ccs32ebony
  //   https://github.com/uhi22/esp32-2.8inch-touch-cheap-yellow-display
  text("Source on github.com/uhi22:", 6, 174, &fonts::Font0, TFT_LIGHTGREY, top_left, 308);
  text("  ccs32ebony  (the ebony box)", 6, 188, &fonts::Font0, TFT_CYAN, top_left, 308);
  text("  esp32-2.8inch-touch-cheap-yellow-display", 6, 200, &fonts::Font0, TFT_CYAN, top_left, 308);

  char stamp[48];
  snprintf(stamp, sizeof(stamp), "display build %s %s", __DATE__, __TIME__);
  text(stamp, 6, 228, &fonts::Font0, TFT_DARKGREY, top_left, 308);
}

// =====================================================================================
// Pages
// =====================================================================================
struct Page { const char* title; void (*drawStatic)(); void (*update)(); bool* dirty; };
static bool alwaysDirty = true;
static const Page pages[] = {
  { "Live",              pageLiveStatic,    pageLiveUpdate,    &alwaysDirty },   // cached text, no flicker
  { "Charge parameters", pageCpdStatic,     pageCpdUpdate,     &dirtyCpd },
  { "Link",              nullptr,           pageLinkUpdate,    &alwaysDirty },
  { "Versions",          nullptr,           pageVersionsUpdate, &alwaysDirty },
};
static const int PAGE_COUNT = sizeof(pages) / sizeof(pages[0]);
static int currentPage = 0;

static void showPage(int page)
{
  currentPage = (page + PAGE_COUNT) % PAGE_COUNT;
  lcd.fillScreen(TFT_BLACK);
  drawHeader(currentPage, PAGE_COUNT, pages[currentPage].title);
  if (pages[currentPage].drawStatic) pages[currentPage].drawStatic();
  pages[currentPage].update();
  drawConnDot();
}

// =====================================================================================
// Setup / loop
// =====================================================================================
static void handleSerial()
{
  static char line[32];
  static size_t n = 0;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\r' || ch == '\n') {
      line[n] = 0;
      n = 0;
      if (strncmp(line, "dump ", 5) == 0) {
        dumpType = -1;
        for (int i = 0; i < NTYPES; i++) if (strcmp(line + 5, TYPES[i]) == 0) dumpType = i;
        Serial.printf("[dump] waiting for %s\n", dumpType >= 0 ? TYPES[dumpType] : "? (unknown type)");
      } else if (line[0]) {
        Serial.println("commands: dump hello|status|session|begin|msg|event|sniffer");
      }
    } else if (n < sizeof(line) - 1) {
      line[n++] = ch;
    }
  }
}

void setup()
{
  Serial.begin(115200);
  delay(200);
  Serial.println("\nebony display");

  pinMode(PIN_LED_R, OUTPUT); pinMode(PIN_LED_G, OUTPUT); pinMode(PIN_LED_B, OUTPUT);
  setLed(false, false, true);
  buildFilter();

  lcd.init();
  lcd.setRotation(1);
  lcd.setBrightness(200);
  showPage(0);

  if (strlen(EBONY_WIFI_PASSWORD) < 8) {
    Serial.println("No Wi-Fi password: copy cyd_config.example.h to cyd_config.h and set it.");
    text("No Wi-Fi password in cyd_config.h", 6, 30, &fonts::Font2, TFT_RED);
    while (true) delay(1000);
  }

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(EBONY_WIFI_SSID, EBONY_WIFI_PASSWORD);

  ws.begin(EBONY_HOST, EBONY_PORT, EBONY_WS_PATH);
  ws.onEvent(onWsEvent);
  ws.setReconnectInterval(2000);
}

void loop()
{
  ws.loop();
  handleSerial();

  // Wi-Fi state changes
  static bool wifiWasUp = false;
  bool wifiUp = WiFi.status() == WL_CONNECTED;
  if (wifiUp != wifiWasUp) {
    if (wifiUp) Serial.printf("[wifi] connected, IP %s, RSSI %d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    else { wifiDrops++; Serial.println("[wifi] lost"); }
    wifiWasUp = wifiUp;
  }

  // keep-alive: the box closes sockets that stay silent for 30 s
  if (wsUp && millis() - lastPingAt > 10000) {
    lastPingAt = millis();
    ws.sendTXT("{\"t\":\"ping\"}");
  }

  // box silent for 5 s: drop the socket, the library reconnects (as the tablet UI does)
  if (wsUp && millis() - lastStatusAt > 5000) {
    Serial.println("[ws] box silent for 5 s, reconnecting");
    ws.disconnect();
    lastStatusAt = millis();
  }

  // touch: left/right edge switches pages
  static bool wasTouched = false;
  int32_t tx, ty;
  bool touched = lcd.getTouch(&tx, &ty);
  if (touched && !wasTouched) {
    if (tx < NAV_ZONE) showPage(currentPage - 1);
    else if (tx >= SCREEN_W - NAV_ZONE) showPage(currentPage + 1);
  }
  wasTouched = touched;


  // redraw at most 5 times per second, only when something changed
  static uint32_t lastDraw = 0;
  if (millis() - lastDraw >= 200) {
    lastDraw = millis();
    const Page& p = pages[currentPage];
    static uint32_t lastStaleCheck = 0;
    if (millis() - lastStaleCheck >= 1000) { lastStaleCheck = millis(); *p.dirty = true; }  // stale greying
    if (*p.dirty) {
      if (p.dirty != &alwaysDirty) *p.dirty = false;
      p.update();
    }
    drawConnDot();
    bool alive = boxAlive();
    setLed(!alive && wsUp, alive, !wsUp);        // green live, red silent, blue no link
  }

  // serial summary every 10 s
  static uint32_t lastLog = 0;
  if (millis() - lastLog > 10000) {
    lastLog = millis();
    Serial.printf("[stat] ws=%d frames=%lu sf=%s beacons=%lu (%.1f/s) net=%lu%s nego=%lu modem=%s/%s session=%lu phase=%d cpd=%d/%d heap=%lu\n",
                  wsUp, frames, sfState, (unsigned long)sfBeacon, beaconRate, (unsigned long)sfNetN,
                  sfNetWarn ? "!" : "", (unsigned long)sfNego, modemFw, modemTag, (unsigned long)sessId,
                  sessPhase, cpdReq.present, cpdRes.present, (unsigned long)ESP.getFreeHeap());
  }
}
