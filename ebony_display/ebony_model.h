// Data types for the ebony display. In a header so the Arduino prototype generator
// sees them before the functions that use them.
#pragma once
#include <stdint.h>

// Value that may be missing in the JSON
struct Opt { bool has = false; float v = 0; };

// Live value with the box time (ms) it was last seen
struct LiveVal { bool has = false; float v = 0; uint32_t ms = 0; };

// One sniffer status frame sample (modem clock: seq counts 250 ms steps)
struct BeaconSample { uint32_t seq, beacon, sof, sack; };

// ChargeParameterDiscovery request (car)
struct CpdReq {
  bool present = false;
  int mode = -1, err = -1, soc = -1, fullSoc = -1, bulkSoc = -1;
  bool ready = false;
  Opt maxU, maxI;
};

// ChargeParameterDiscovery response (charger)
struct CpdRes {
  bool present = false;
  int rc = -1, processing = -1;
  Opt maxU, maxI, minU, minI, maxP;
};
