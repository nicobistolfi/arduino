#include "../legs_probe.h"
#include <cassert>

int main() {
  LegsProbe probe;
  assert(probe.due(0));
  probe.start(0);
  auto first = probe.id;
  assert(!probe.due(10000));  // a manual request shares the active probe
  assert(!probe.accepts(first + 1, 10));
  assert(!probe.accepts(first, LegsProbe::timeoutMs));
  probe.finish(false, LegsProbe::timeoutMs);
  assert(!probe.accepts(first, 1501));
  assert(!probe.due(4999));
  assert(probe.due(5000));

  probe.start(5000);
  assert(!probe.accepts(first, 5001));
  assert(probe.accepts(probe.id, 5012));
  probe.finish(true, 5012);
  assert(probe.verified && probe.elapsed == 12);
  assert(!probe.accepts(probe.id, 5013));
  assert(!probe.due(14999) && probe.due(15000));

  probe.id = UINT32_MAX;
  probe.start(UINT32_MAX - 5);
  assert(probe.id == 1 && probe.accepts(1, 4));
  probe.finish(true, 4);
  assert(probe.elapsed == 10);
}
