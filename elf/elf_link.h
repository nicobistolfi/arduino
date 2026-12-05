// ESP-NOW link between the elf's main board (initiator) and the legs board (responder).
//
// Header-only. The canonical copy is elf/elf_link.h; elf-legs/elf_link.h is a symlink to it,
// so both boards always speak the same protocol.
//
// Main -> legs:  START {a = kick_ms, b = kick_gap_ms, c = max_ms}   start kicking; the legs board runs the
//                                                                    hold/release cycle itself
//                STOP                                               release the relay now
//                PULSE {a = ms}                                     one short press (serial "k" test)
//                HEARTBEAT                                          sent every second while kicking (watchdog)
//                PING                                               legs answers with STATUS right away
// Legs -> main:  STATUS {state, a = uptime_s}                       once a second, after a state change, and on PING
//
// START, STOP and PULSE are sent several times back to back with the same seq number (a lost frame
// would otherwise miss a show); the receiver ignores the repeats.
//
// ESP-NOW travels on the WiFi channel the radio is on. Both boards join the same WiFi network,
// so they end up on the router's channel without any extra setup.

#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>

namespace elflink {

const uint8_t MAGIC = 0xE1;
const uint8_t VERSION = 1;

enum Type : uint8_t { START = 1, STOP = 2, PULSE = 3, HEARTBEAT = 4, PING = 5, STATUS = 6 };
enum LegsState : uint8_t { LEGS_IDLE = 0, LEGS_KICKING = 1 };

struct __attribute__((packed)) Frame {
  uint8_t magic;
  uint8_t version;
  uint8_t type;
  uint8_t seq;
  uint8_t state;   // legs -> main: LegsState
  uint32_t a, b, c;
};

// Called on the WiFi task: copy what you need and return. Never touch pins or Serial from here.
typedef void (*ReceiveFn)(const Frame& frame, int rssi);

namespace detail {
inline uint8_t peerMac[6];
inline ReceiveFn onReceive = nullptr;
inline uint8_t seq = 0;
inline volatile uint32_t sendFailures = 0;

inline bool isUnset(const uint8_t* mac) {
  for (int i = 0; i < 6; i++) if (mac[i] != 0) return false;
  return true;
}

inline void receive(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
  if (onReceive == nullptr || len != (int)sizeof(Frame)) return;
  if (memcmp(info->src_addr, peerMac, 6) != 0) return;  // only the paired board
  Frame frame;
  memcpy(&frame, data, sizeof(frame));
  if (frame.magic != MAGIC || frame.version != VERSION) return;
  onReceive(frame, info->rx_ctrl != nullptr ? info->rx_ctrl->rssi : 0);
}
}  // namespace detail

inline bool macIsSet(const uint8_t* mac) { return !detail::isUnset(mac); }

// Starts ESP-NOW and pairs with `mac`. Call after WiFi.mode(WIFI_STA).
inline bool begin(const uint8_t* mac, ReceiveFn onReceive) {
  memcpy(detail::peerMac, mac, 6);
  detail::onReceive = onReceive;
  if (esp_now_init() != ESP_OK) return false;
  esp_now_register_recv_cb(detail::receive);
  if (detail::isUnset(mac)) return false;  // radio is up (so the MAC can be printed), but there's nobody to talk to
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = 0;      // 0 = whatever channel the radio is on
  peer.encrypt = false;
  return esp_now_add_peer(&peer) == ESP_OK;
}

// Sends one frame `repeats` times with the same seq (the receiver drops the repeats).
// Returns false if any send couldn't be queued. Non-blocking.
inline bool send(uint8_t type, uint8_t state = 0, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0, int repeats = 1) {
  if (detail::isUnset(detail::peerMac)) return false;
  Frame frame = { MAGIC, VERSION, type, ++detail::seq, state, a, b, c };
  bool ok = true;
  for (int i = 0; i < repeats; i++) {
    if (esp_now_send(detail::peerMac, (const uint8_t*)&frame, sizeof(frame)) != ESP_OK) {
      detail::sendFailures = detail::sendFailures + 1;
      ok = false;
    }
  }
  return ok;
}

inline const char* typeName(uint8_t type) {
  switch (type) {
    case START: return "START";
    case STOP: return "STOP";
    case PULSE: return "PULSE";
    case HEARTBEAT: return "HEARTBEAT";
    case PING: return "PING";
    case STATUS: return "STATUS";
    default: return "?";
  }
}

inline const char* legsStateName(uint8_t state) {
  return state == LEGS_KICKING ? "KICKING" : "IDLE";
}

}  // namespace elflink
