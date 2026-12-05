#include "../projector_gate.h"
#include <assert.h>
#include <initializer_list>

int main() {
  ProjectorGate gate;
  assert(!gate.ready);
  gate.onState("idle");  // startup retained idle is not live proof
  assert(!gate.ready);
  gate.request(1, 1);
  gate.acknowledge("00000001-00000001:idle", true);
  assert(!gate.ready);
  gate.acknowledge("00000001-00000001:idle", false);
  assert(gate.ready);
  gate.inhibit();  // show end, before sending stop
  gate.onState("idle");
  gate.acknowledge("00000001-00000001:idle", false);
  assert(!gate.ready);  // cached state and delayed old reply cannot release handoff
  gate.request(1, 2);
  gate.acknowledge("00000001-00000002:busy", false);
  assert(!gate.ready);
  gate.onState("idle");  // missed busy/idle handled by live query
  assert(!gate.ready);
  gate.request(1, 3);
  gate.acknowledge("00000001-00000002:idle", false);
  assert(!gate.ready);
  gate.acknowledge("00000001-00000003:idle", false);
  assert(gate.ready);
  for (const char* state : {"busy", "offline", "unknown"}) {
    gate.onState(state);
    assert(!gate.ready);
    gate.request(2, 1);  // reconnect / restarted player confirms current loop
    gate.acknowledge("00000002-00000001:idle", false);
    assert(gate.ready);
  }
  bool needsLow = true;
  assert(!gate.motionAllowed(true, true, true, needsLow));  // held high across idle
  assert(!gate.motionAllowed(true, true, false, needsLow));
  assert(gate.motionAllowed(true, true, true, needsLow));  // fresh motion
  needsLow = true;  // startShow consumes the edge
  assert(!gate.motionAllowed(true, true, true, needsLow));
  assert(!gate.motionAllowed(true, false, false, needsLow));  // OFF stays OFF
  assert(!gate.motionAllowed(true, true, true, needsLow));
  assert(!gate.motionAllowed(false, true, false, needsLow));
  gate.inhibit();  // MQTT disconnect or inbox overflow
  gate.acknowledge("00000002-00000001:idle", false);
  assert(!gate.ready);
}
