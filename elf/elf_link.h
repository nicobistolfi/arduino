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
//                PING {a = token}                                   request a round trip
// Legs -> main:  PONG {a = token, b = radio channel}                echoes a nonzero probe token
//                STATUS {state, a = uptime_s}                       once a second, after a state change, and on legacy PING
//
// START, STOP and PULSE are sent several times back to back with the same seq number (a lost frame
// would otherwise miss a show); the receiver ignores the repeats.
//
// ESP-NOW travels on the WiFi channel the radio is on. Both boards join the same WiFi network,
// and must use the same 2.4 GHz channel, including on multi-AP networks.

#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>

namespace elflink {

const uint8_t MAGIC = 0xE1;
const uint8_t VERSION = 1;

enum Type : uint8_t { START = 1, STOP = 2, PULSE = 3, HEARTBEAT = 4, PING = 5, STATUS = 6, PONG = 7 };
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
inline uint8_t commandSeq = 0;
// The driver reports delivery per peer, without an application token. Attribute a
// callback to a probe only while it is the sole outstanding transmission.
inline bool trackDelivery = false;
inline portMUX_TYPE txLock = portMUX_INITIALIZER_UNLOCKED;
inline unsigned outstanding = 0;
inline uint32_t isolatedProbe = 0, deliveredToken = 0, failedToken = 0;

inline void sent(const esp_now_send_info_t*, esp_now_send_status_t status) {
  portENTER_CRITICAL(&txLock);
  if (isolatedProbe) {
    if (status == ESP_NOW_SEND_SUCCESS) deliveredToken = isolatedProbe;
    else failedToken = isolatedProbe;
    isolatedProbe = 0;
  }
  if (outstanding) --outstanding;
  portEXIT_CRITICAL(&txLock);
}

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
inline esp_err_t begin(const uint8_t* mac, ReceiveFn onReceive, bool trackDelivery = false) {
  memcpy(detail::peerMac, mac, 6);
  detail::onReceive = onReceive;
  if (detail::isUnset(mac)) return ESP_ERR_INVALID_ARG;
  esp_err_t err = esp_now_init();
  if (err != ESP_OK) return err;
  err = esp_now_register_recv_cb(detail::receive);
  if (err == ESP_OK && trackDelivery) err = esp_now_register_send_cb(detail::sent);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = 0;  // current Wi-Fi channel
  peer.ifidx = WIFI_IF_STA;
  if (err == ESP_OK) err = esp_now_add_peer(&peer);
  if (err != ESP_OK) esp_now_deinit();
  detail::trackDelivery = trackDelivery && err == ESP_OK;
  return err;
}

inline const char* probeTimeout(uint32_t token) {
  portENTER_CRITICAL(&detail::txLock);
  bool delivered = detail::deliveredToken == token;
  bool failed = detail::failedToken == token;
  portEXIT_CRITICAL(&detail::txLock);
  if (delivered) return "delivered_no_pong";
  if (failed) return "radio_delivery_failed";
  return "delivery_unknown_no_pong";
}

// Sends one frame `repeats` times with the same seq (the receiver drops the repeats).
// Returns the ESP error if any transmission could not be queued. Non-blocking.
inline esp_err_t send(uint8_t type, uint8_t state = 0, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0, int repeats = 1) {
  if (detail::isUnset(detail::peerMac)) return ESP_ERR_INVALID_ARG;
  // Only actuator commands participate in duplicate suppression on the legs board.
  uint8_t seq = 0;
  if (type == START || type == STOP || type == PULSE) seq = ++detail::commandSeq;
  Frame frame = { MAGIC, VERSION, type, seq, state, a, b, c };
  esp_err_t result = ESP_OK;
  for (int i = 0; i < repeats; i++) {
    if (detail::trackDelivery) {
      portENTER_CRITICAL(&detail::txLock);
      detail::isolatedProbe = (detail::outstanding == 0 && type == PING) ? a : 0;
      ++detail::outstanding;
      portEXIT_CRITICAL(&detail::txLock);
    }
    esp_err_t err = esp_now_send(detail::peerMac, (const uint8_t*)&frame, sizeof(frame));
    if (err != ESP_OK) {
      if (detail::trackDelivery) {
        portENTER_CRITICAL(&detail::txLock);
        --detail::outstanding;
        detail::isolatedProbe = 0;
        portEXIT_CRITICAL(&detail::txLock);
      }
      result = err;
    }
  }
  return result;
}

inline const char* typeName(uint8_t type) {
  switch (type) {
    case START: return "START";
    case STOP: return "STOP";
    case PULSE: return "PULSE";
    case HEARTBEAT: return "HEARTBEAT";
    case PING: return "PING";
    case STATUS: return "STATUS";
    case PONG: return "PONG";
    default: return "?";
  }
}

inline const char* legsStateName(uint8_t state) {
  return state == LEGS_KICKING ? "KICKING" : "IDLE";
}

}  // namespace elflink
