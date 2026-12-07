// Application-level round-trip verification. All times use the main board's millis() clock.
#pragma once
#include <stdint.h>

struct LegsProbe {
  static constexpr uint32_t timeoutMs = 1500;
  uint32_t id = 0;
  uint32_t started = 0;
  uint32_t elapsed = 0;
  bool pending = false;
  bool verified = false;
  bool attempted = false;

  bool due(uint32_t now) const {
    return !pending && (!attempted || now - started >= (verified ? 10000u : 5000u));
  }

  void start(uint32_t now) {
    if (++id == 0) ++id;  // zero is reserved for a legacy ping
    started = now;
    attempted = pending = true;
  }

  bool accepts(uint32_t token, uint32_t received) const {
    return pending && token == id && received - started < timeoutMs;
  }

  void finish(bool ok, uint32_t now) {
    verified = ok;
    elapsed = now - started;
    pending = false;
  }
};
