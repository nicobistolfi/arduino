#pragma once
#include <stdio.h>
#include <string.h>

// loop() owns this gate. Only a matching live reply can establish readiness;
// retained idle and cooldown expiry cannot complete a pending handoff.
struct ProjectorGate {
  bool ready = false;
  char query[32] = {};

  // Called only in IDLE, after warm-up/cooldown. Low during the wait is discarded.
  bool motionAllowed(bool connected, bool automatic, bool high, bool& needsLow) {
    if (!connected || !ready || !automatic) needsLow = true;
    else if (!high) needsLow = false;
    return connected && ready && automatic && high && !needsLow;
  }

  void inhibit() {
    ready = false;
    query[0] = '\0';
  }

  void request(unsigned long boot, unsigned long sequence) {
    snprintf(query, sizeof(query), "%08lx-%08lx", boot, sequence);
  }

  void onState(const char* value) {
    if (strcmp(value, "idle") != 0) inhibit();
  }

  void acknowledge(const char* payload, bool retained) {
    size_t n = strlen(query);
    if (!retained && n && strncmp(payload, query, n) == 0 &&
        strcmp(payload + n, ":idle") == 0) {
      ready = true;
      query[0] = '\0';
    }
  }
};
