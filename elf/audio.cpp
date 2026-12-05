#include "audio.h"

#include <atomic>
#include <DFRobotDFPlayerMini.h>

namespace audio {
namespace {

// This module's serial clock runs 10-15% slow and drifts (clean replies at 8400-8800 baud one day, 8000-8400
// the next; nothing usable at 9600), so the speed is searched at every boot: see findBaud(). A normal DFPlayer
// uses 9600. DF_BAUD is only the starting point.
const unsigned long DF_BAUD          = 8600;
const unsigned long SCAN_FROM        = 7600;
const unsigned long SCAN_TO          = 9800;
const unsigned long SCAN_STEP        = 200;
const unsigned long PROBE_WAIT_MS    = 120;   // a reply is ~10 bytes, about 12 ms at this speed

const unsigned long BOOT_WAIT_MS     = 1500;  // DFPlayer needs ~1-2 s after power-up before it answers
const unsigned long RETRY_MS         = 3000;  // if not found, look for it again this often (e.g. after a wiring fix)
const unsigned long SETTLE_MS        = 100;   // after playTrack(), BUSY isn't trusted for this long
const unsigned long BUSY_DEBOUNCE_MS = 20;    // BUSY must hold LOW this long to count as playing
const unsigned long BUSY_FINISH_MS   = 400;   // ...and HIGH this long to count as finished: BUSY blips HIGH for 150-350 ms at track start
const unsigned long START_GRACE_MS   = 1500;  // after playTrack(), isPlaying() stays true this long whatever BUSY does

enum Status : uint8_t { PENDING, READY, MISSING };

HardwareSerial dfSerial(2);
DFRobotDFPlayerMini player;
std::atomic<uint8_t> status{PENDING};  // written by the init task, read by loop()
int busy = -1;
std::atomic<uint8_t> wantedVolume{25};  // set by begin()/setVolume(); update() sends it when it changes
uint8_t sentVolume = 255;               // last volume sent to the player (255 = none yet)

int busyStable = HIGH;          // debounced BUSY level (HIGH = idle)
int busyCandidate = HIGH;
unsigned long busyCandidateSince = 0;
unsigned long playAt = 0;
bool playRequested = false;
bool started = false;

void logf(const char* format, ...) {
  unsigned long now = millis();
  Serial.printf("[%lu.%03lus] audio: ", now / 1000, now % 1000);
  va_list args;
  va_start(args, format);
  Serial.vprintf(format, args);
  va_end(args);
  Serial.println();
}

unsigned long activeBaud = DF_BAUD;  // speed currently in use (set by findBaud())

// Sends a raw "query volume" and says whether a clean 7E..EF reply came back at the current speed.
bool probe() {
  static const uint8_t queryVolume[10] = {0x7E, 0xFF, 0x06, 0x43, 0x00, 0x00, 0x00, 0xFE, 0xB8, 0xEF};
  while (dfSerial.available()) dfSerial.read();
  dfSerial.write(queryVolume, 10);
  dfSerial.flush();
  uint8_t got[16];
  size_t n = 0;
  unsigned long start = millis();
  while (millis() - start < PROBE_WAIT_MS && n < sizeof(got)) {
    while (dfSerial.available() && n < sizeof(got)) got[n++] = dfSerial.read();
    delay(1);
  }
  return n >= 10 && got[0] == 0x7E && got[3] == 0x43 && got[9] == 0xEF;
}

// Finds the speed the module's drifting clock runs at: probes every SCAN_STEP baud, takes the longest run of
// speeds that gave clean replies, and uses its middle (the most tolerant spot). If none answers, keeps the old speed.
void findBaud(bool verbose) {
  unsigned long bestFrom = 0, bestTo = 0, runFrom = 0;
  bool inRun = false;
  for (unsigned long baud = SCAN_FROM; baud <= SCAN_TO; baud += SCAN_STEP) {
    dfSerial.updateBaudRate(baud);
    if (probe()) {
      if (!inRun) { runFrom = baud; inRun = true; }
      if (bestFrom == 0 || baud - runFrom > bestTo - bestFrom) { bestFrom = runFrom; bestTo = baud; }
    } else {
      inRun = false;
    }
  }
  if (bestFrom == 0) {
    dfSerial.updateBaudRate(activeBaud);
    if (verbose) logf("serial speed: no clean reply between %lu and %lu baud, staying at %lu", SCAN_FROM, SCAN_TO, activeBaud);
    return;
  }
  unsigned long chosen = (bestFrom + bestTo) / 2;
  dfSerial.updateBaudRate(chosen);
  if (verbose || chosen != activeBaud) logf("serial speed: clean replies from %lu to %lu baud, using %lu", bestFrom, bestTo, chosen);
  activeBaud = chosen;
}

// The library's begin() reports success without checking for a player in ACK mode, and always
// in no-ACK mode, so presence is confirmed with a query (readVolume() returns -1 on a 500 ms timeout).
bool tryInit(bool ack, bool reset) {
  player.begin(dfSerial, ack, reset);
  uint8_t type = player.readType();  // after a reset: the "card online" message, or a timeout error
  bool online = reset && (type == DFPlayerCardOnline || type == DFPlayerUSBOnline || type == DFPlayerCardUSBOnline);
  return player.readVolume() >= 0 || online;
}

// First run (arg = nullptr): at boot, logs every step. Retries (arg != nullptr): log only on success,
// so a missing player doesn't fill the log every 3 s.
void initTask(void* arg) {
  bool retry = arg != nullptr;
  if (!retry) vTaskDelay(pdMS_TO_TICKS(BOOT_WAIT_MS));
  findBaud(!retry);
  bool found = tryInit(true, false);
  if (found) {
    logf("DFPlayer found (ACK mode)");
  } else {
    if (!retry) logf("no answer in ACK mode, retrying without ACK and with a reset (clone boards)");
    found = tryInit(false, true);
    if (found) logf("DFPlayer found (no-ACK mode, after reset)");
  }
  if (found) {
    // From here on, commands never wait for ACKs: a lost ACK would stall the next command up to 500 ms.
    // (disableACK() is private; begin() without a reset just switches the mode, sending nothing.)
    player.begin(dfSerial, false, false);
    sentVolume = wantedVolume;
    player.volume(sentVolume);
    logf("ready, volume %u", sentVolume);
    status = READY;
  } else {
    if (!retry) logf("DFPlayer NOT found: check wiring and SD card. Running without audio, looking again every 3 s.");
    status = MISSING;
  }
  vTaskDelete(nullptr);
}

}  // namespace

void begin(int rxPin, int txPin, int busyPin, uint8_t volume) {
  busy = busyPin;
  wantedVolume = volume > 30 ? 30 : volume;
  pinMode(busy, INPUT_PULLUP);  // reads HIGH (idle) if nothing is connected
  dfSerial.begin(DF_BAUD, SERIAL_8N1, rxPin, txPin);
  xTaskCreate(initTask, "dfplayer-init", 4096, nullptr, 1, nullptr);
}

bool ready() {
  return status == READY;
}

// Raw check of the serial link, bypassing the library. Meant for a player that isn't found.
// Sends two raw frames and logs every byte that arrives after each:
//   1. "query volume": a normal DFPlayer answers 7E FF 06 43 ... EF
//   2. "reset" (then waits 2 s): a normal DFPlayer announces its SD card, 7E FF 06 3F ... EF
//   - nothing: the player doesn't answer, or its TX doesn't reach the RX pin (power, wires, dead chip)
//   - our own frame echoed back: TX is jumpered to RX (loopback test: the ESP32 side works)
void diagnoseSend(const char* name, const uint8_t* frame, unsigned long waitMs) {
  while (dfSerial.available()) dfSerial.read();  // drop old bytes
  dfSerial.write(frame, 10);
  dfSerial.flush();
  unsigned long start = millis();
  uint8_t got[48];
  size_t n = 0;
  while (millis() - start < waitMs) {
    while (dfSerial.available() && n < sizeof(got)) got[n++] = dfSerial.read();
    delay(1);
  }
  if (n == 0) {
    logf("diagnose [%s]: NOTHING back", name);
    return;
  }
  char hex[3 * sizeof(got) + 1];
  for (size_t i = 0; i < n; i++) snprintf(hex + 3 * i, 4, "%02X ", got[i]);
  logf("diagnose [%s]: %u bytes: %s", name, (unsigned)n, hex);
  if (n == 10 && memcmp(got, frame, 10) == 0) logf("diagnose [%s]: our own frame echoed back (TX looped to RX)", name);
  else if (n >= 4 && got[0] == 0x7E && got[n - 1] == 0xEF) logf("diagnose [%s]: well-formed DFPlayer frame", name);
  else logf("diagnose [%s]: NOT a standard 7E..EF frame", name);
}

void diagnose() {
  if (ready()) {
    logf("diagnose: the player is already working");
    return;
  }
  static const uint8_t queryVolume[10] = {0x7E, 0xFF, 0x06, 0x43, 0x00, 0x00, 0x00, 0xFE, 0xB8, 0xEF};
  static const uint8_t reset[10]       = {0x7E, 0xFF, 0x06, 0x0C, 0x00, 0x00, 0x00, 0xFE, 0xEF, 0xEF};
  diagnoseSend("query volume", queryVolume, 600);
  diagnoseSend("reset", reset, 2000);

  // Some clone chips run their serial clock several percent off. Retry the query at other speeds: a clean
  // 7E..EF reply at one of them means the module's clock is off, and the sketch can use that speed.
  static const unsigned long bauds[] = {8000, 8400, 8800, 9200, 10000, 10400, 10800, 11200};
  for (unsigned long baud : bauds) {
    dfSerial.updateBaudRate(baud);
    char label[24];
    snprintf(label, sizeof(label), "query @%lu", baud);
    diagnoseSend(label, queryVolume, 400);
  }
  dfSerial.updateBaudRate(activeBaud);
  logf("diagnose: done (back at %lu)", activeBaud);
}

const char* statusText() {
  switch (status) {
    case READY:   return "DFPlayer FOUND";
    case MISSING: return "DFPlayer NOT FOUND (check wiring/power/SD card; retrying every 3 s)";
    default:      return "DFPlayer: still checking...";
  }
}

void update() {
  unsigned long now = millis();
  // One clear summary line, from loop() (not the init task), the first time the check has finished.
  static bool reported = false;
  if (!reported && status != PENDING) {
    reported = true;
    logf("*** %s ***", statusText());
  }
  if (status == MISSING) {
    // Look for the player again every RETRY_MS, in the background like at boot.
    static unsigned long missingSince = 0;
    if (missingSince == 0) missingSince = now | 1;
    if (now - missingSince >= RETRY_MS) {
      missingSince = 0;
      status = PENDING;
      xTaskCreate(initTask, "dfplayer-init", 4096, (void*)1, 1, nullptr);
    }
    return;
  }
  if (!ready()) return;

  if (wantedVolume != sentVolume) {  // a setVolume() made before or during init, or since
    sentVolume = wantedVolume;
    player.volume(sentVolume);
    logf("volume %u", sentVolume);
  }

  int raw = digitalRead(busy);
  if (raw != busyCandidate) {
    busyCandidate = raw;
    busyCandidateSince = now;
  } else if (busyStable != busyCandidate &&
             now - busyCandidateSince >= (busyCandidate == HIGH ? BUSY_FINISH_MS : BUSY_DEBOUNCE_MS)) {
    busyStable = busyCandidate;
    logf("BUSY -> %s", busyStable == LOW ? "LOW (playing)" : "HIGH (idle)");
  }
  if (playRequested && !started && now - playAt >= SETTLE_MS && busyStable == LOW) {
    started = true;
    logf("track playing (BUSY LOW %lu ms after play)", now - playAt);
  }

  // Messages from the player (errors, track finished). available() only parses what's already received.
  if (player.available()) {
    uint8_t type = player.readType();
    uint16_t value = player.read();
    if (type == DFPlayerError) {
      const char* reason = value == 5 ? "file index out of bound (no such track)"
                         : value == 6 ? "cannot find file"
                         : value == 2 ? "card sleeping"
                         : value == 4 ? "checksum mismatch" : "error";
      logf("player error %u: %s", value, reason);
    } else if (type == DFPlayerPlayFinished) {
      logf("player says track %u finished", value);
    } else if (type == DFPlayerCardRemoved) {
      logf("SD card removed");
    } else if (type == DFPlayerCardInserted || type == DFPlayerCardOnline) {
      logf("SD card ready");
    }
  }
}

bool playTrack(uint16_t track) {
  if (!ready()) return false;
  player.play(track);
  playAt = millis();
  playRequested = true;
  started = false;
  logf("play track %u", track);
  return true;
}

void stop() {
  if (!ready()) return;
  player.stop();
  playRequested = false;
  logf("stop");
}

// Applied by the next update(), or at init if the player isn't set up yet.
void setVolume(uint8_t volume) {
  wantedVolume = volume > 30 ? 30 : volume;
}

bool isPlaying() {
  if (!ready()) return false;
  if (playRequested && millis() - playAt < START_GRACE_MS) return true;  // just asked to play: assume it is (BUSY glitches at the start)
  return busyStable == LOW;
}

bool trackStarted() {
  return ready() && playRequested && started;
}

unsigned long msSincePlay() {
  return millis() - playAt;
}

}  // namespace audio
