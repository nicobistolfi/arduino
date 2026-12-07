// Elf legs: the responder board. It only drives the relay across the elf toy's "try me" button.
//
// The main board (../elf) owns the show: PIR, spotlight, sound, MQTT. Over ESP-NOW it tells this board:
//   START {kick_ms, kick_gap_ms, max_ms}  begin kicking: relay held for kick_ms, released for kick_gap_ms, repeat
//   STOP                                  release the relay now
//   PULSE {ms}                            one short press (the main board's serial "k" test)
//   HEARTBEAT / PING                      keep-alive / "tell me your status"
// and this board answers with STATUS (state + uptime) once a second.
//
// The kick cycle runs here from the moment START arrives, so one lost frame never drops a press.
// Failsafes so the relay can never stay closed: STOP, max_ms elapsed, or no show heartbeat
// for HEARTBEAT_TIMEOUT_MS (the main board sends a HEARTBEAT every second while kicking).
//
// Board: ESP32 Dev Module (30-pin, CP2102 USB), powered by its own USB 5V supply. See README.md.
// Fully non-blocking: all timing uses millis().

#include <WiFi.h>
#include "elf_link.h"  // symlink to ../elf/elf_link.h, the shared ESP-NOW protocol

#if __has_include("secrets.h")
#include "secrets.h"  // WIFI_SSID, WIFI_PASSWORD, MAIN_MAC (not committed)
#else
#error "Missing secrets.h: copy secrets.example.h to secrets.h and fill in your details."
#endif

#if !defined(WIFI_SSID) || !defined(WIFI_PASSWORD) || !defined(MAIN_MAC)
#error "secrets.h is missing WIFI_SSID, WIFI_PASSWORD or MAIN_MAC: copy them from secrets.example.h."
#endif

// ---- Pins ----
const int RELAY_PIN = 25;  // -> 1k -> PN2222 base (10k to GND); collector -> relay coil. HIGH = pressed.
                           // (Never use GPIO6-11 on the ESP32: they run the flash chip.)
#ifndef LED_BUILTIN
#define LED_BUILTIN 2      // blue on-board LED on 30-pin ESP32 DevKit boards; mirrors the relay
#endif

// ---- Timings (ms) ----
const unsigned long HEARTBEAT_TIMEOUT_MS = 3000;  // kicking with no show heartbeat this long: let go
const unsigned long STATUS_EVERY_MS      = 1000;  // STATUS to the main board this often
const unsigned long MIN_KICK_MS = 100, MAX_KICK_MS = 60000;
const unsigned long MIN_GAP_MS  = 20,  MAX_GAP_MS  = 2000;
const unsigned long MAX_RUN_MS  = 600000;         // upper limit for max_ms, whatever the main board asks
const unsigned long MAX_PULSE_MS = 2000;

const uint8_t mainMac[6] = MAIN_MAC;

// ---- State ----
elflink::LegsState legsState = elflink::LEGS_IDLE;
bool relayClosed = false;
unsigned long runStartedAt = 0;      // START arrival: the kick cycle is timed from here
unsigned long kickMs = 5000, kickGapMs = 100, maxRunMs = 0;
unsigned long lastShowHeartbeatAt = 0;
unsigned long lastStatusAt = 0;
bool pulsing = false;                // a PULSE press is running
unsigned long pulseUntil = 0;
bool haveLastCmd = false;
uint8_t lastCmdSeq = 0;              // START/STOP/PULSE are sent 3x with the same seq; the repeats are ignored
bool linkReady = false;
unsigned long lastSetupAt = 0;
bool statusDue = false;              // send a STATUS from loop() soon (after a state change or PING)

// Hand-off from the WiFi task (ESP-NOW receive callback) to loop().
struct Incoming { elflink::Frame frame; };
QueueHandle_t inbox = nullptr;

// ---------------------------------------------------------------- logging

void printTimestamp() {
  unsigned long now = millis();
  Serial.printf("[%lu.%03lus] ", now / 1000, now % 1000);
}

void logLine(const char* message) {
  printTimestamp();
  Serial.println(message);
}

// ---------------------------------------------------------------- relay

void setRelay(bool closed) {
  digitalWrite(RELAY_PIN, closed ? HIGH : LOW);
  digitalWrite(LED_BUILTIN, closed ? HIGH : LOW);
  relayClosed = closed;
}

// During a run: hold the button for kickMs, let go for kickGapMs, press again, and so on.
// Timed from START's arrival (same cycle the main board used to drive itself), so it never drifts.
void updateKickCycle(unsigned long sinceStart) {
  unsigned long period = kickMs + kickGapMs;
  unsigned long cycle = sinceStart / period;
  bool hold = sinceStart % period < kickMs;
  if (hold && !relayClosed) {
    setRelay(true);
    printTimestamp();
    if (cycle == 0) Serial.println("elf -> HELD");
    else Serial.printf("elf -> HELD again (re-press %lu)\n", cycle);
  } else if (!hold && relayClosed) {
    setRelay(false);
    logLine("elf -> gap");
  }
}

void stopKicking(const char* why) {
  bool wasKicking = legsState == elflink::LEGS_KICKING;
  if (relayClosed) {
    setRelay(false);
    logLine("elf -> RELEASED");
  }
  pulsing = false;
  if (wasKicking) {
    legsState = elflink::LEGS_IDLE;
    printTimestamp();
    Serial.printf("state -> IDLE (%s)\n", why);
    statusDue = true;
  }
}

// ---------------------------------------------------------------- ESP-NOW

// Runs on the WiFi task: only copies the frame into the queue; loop() acts on it.
void onFrame(const elflink::Frame& frame, int) {
  Incoming in = { frame };
  xQueueSend(inbox, &in, 0);  // drop if the queue is full
}

void sendStatus() {
  elflink::send(elflink::STATUS, legsState, millis() / 1000);
  lastStatusAt = millis();
  statusDue = false;
}

void handleFrame(const elflink::Frame& f) {
  unsigned long now = millis();

  bool isCommand = f.type == elflink::START || f.type == elflink::STOP || f.type == elflink::PULSE;
  if (isCommand) {
    if (haveLastCmd && f.seq == lastCmdSeq) return;  // a repeat of a command already handled
    haveLastCmd = true;
    lastCmdSeq = f.seq;
  }

  switch (f.type) {
    case elflink::START: {
      if (f.a < MIN_KICK_MS || f.a > MAX_KICK_MS || f.b < MIN_GAP_MS || f.b > MAX_GAP_MS || f.c == 0) {
        printTimestamp();
        Serial.printf("ignored: START out of range (kick_ms=%lu kick_gap_ms=%lu max_ms=%lu)\n",
                      (unsigned long)f.a, (unsigned long)f.b, (unsigned long)f.c);
        return;
      }
      kickMs = f.a;
      kickGapMs = f.b;
      maxRunMs = min((unsigned long)f.c, MAX_RUN_MS);
      pulsing = false;
      lastShowHeartbeatAt = now;
      runStartedAt = now;
      legsState = elflink::LEGS_KICKING;
      printTimestamp();
      Serial.printf("START kick_ms=%lu kick_gap_ms=%lu max_ms=%lu\n", kickMs, kickGapMs, maxRunMs);
      logLine("state -> KICKING");
      updateKickCycle(0);
      statusDue = true;
      break;
    }
    case elflink::STOP:
      logLine("STOP");
      stopKicking("STOP");
      statusDue = true;  // always confirm, even if already idle
      break;
    case elflink::PULSE:
      if (legsState == elflink::LEGS_KICKING) {
        logLine("PULSE ignored: already kicking");
      } else {
        pulseUntil = now + constrain((unsigned long)f.a, 20UL, MAX_PULSE_MS);
        pulsing = true;
        setRelay(true);
        logLine("PULSE -> PRESSED");
      }
      break;
    case elflink::PING:
      if (f.a) elflink::send(elflink::PONG, legsState, f.a, WiFi.channel());
      else statusDue = true;  // legacy main board
      break;
    case elflink::HEARTBEAT:
      lastShowHeartbeatAt = now;
      break;
    default:
      break;
  }
}

// ---------------------------------------------------------------- main

void setupLink() {
  lastSetupAt = millis();
  esp_err_t err = elflink::begin(mainMac, onFrame);
  linkReady = err == ESP_OK;
  printTimestamp();
  if (!linkReady) {
    Serial.printf("ESP-NOW setup failed: %s (check MAIN_MAC)\n", esp_err_to_name(err));
    return;
  }
  Serial.printf("ESP-NOW ready, listening to main board %02X:%02X:%02X:%02X:%02X:%02X\n",
                mainMac[0], mainMac[1], mainMac[2], mainMac[3], mainMac[4], mainMac[5]);
}

void setup() {
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);  // first thing: relay open at boot
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);

  Serial.begin(115200);
  logLine("Elf legs starting");

  inbox = xQueueCreate(10, sizeof(Incoming));

  // Joining the same WiFi as the main board puts this radio on the router's channel, which ESP-NOW needs.
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // modem sleep would delay incoming frames
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  printTimestamp();
  Serial.printf("ESP-NOW: this board's MAC %s (put it in the main board's secrets.h as LEGS_MAC)\n",
                WiFi.macAddress().c_str());

  setupLink();
}

void loop() {
  unsigned long now = millis();

  static bool wifiWasConnected = false;
  bool wifiConnected = WiFi.status() == WL_CONNECTED;
  if (wifiConnected != wifiWasConnected) {
    wifiWasConnected = wifiConnected;
    printTimestamp();
    if (wifiConnected) {
      Serial.printf("WiFi connected to %s, channel %d, signal %d dBm\n", WIFI_SSID, WiFi.channel(), WiFi.RSSI());
    } else {
      Serial.println("WiFi disconnected, retrying (ESP-NOW only works on the main board's channel)");
    }
  }

  Incoming in;
  while (inbox != nullptr && xQueueReceive(inbox, &in, 0) == pdTRUE) {
    handleFrame(in.frame);
  }

  if (legsState == elflink::LEGS_KICKING) {
    now = millis();  // handleFrame may have started the run after the loop sampled now
    unsigned long sinceStart = now - runStartedAt;
    if (sinceStart >= maxRunMs) {
      stopKicking("max_ms reached");
    } else if (now - lastShowHeartbeatAt >= HEARTBEAT_TIMEOUT_MS) {
      stopKicking("main board went silent");
    } else {
      updateKickCycle(sinceStart);
    }
  } else if (pulsing && now >= pulseUntil) {
    setRelay(false);
    pulsing = false;
    logLine("PULSE -> RELEASED");
  }

  if (!linkReady && now - lastSetupAt >= 5000) setupLink();
  if (linkReady && (statusDue || now - lastStatusAt >= STATUS_EVERY_MS)) {
    sendStatus();
  }
}
