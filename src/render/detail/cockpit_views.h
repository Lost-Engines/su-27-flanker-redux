#pragma once
#include <functional>
#include "math/attitude.h"
#include "io/address_space.h"

namespace flanker::detail {

basis3s cockpit_view_basis(basis3s const &aircraft, int yaw, int pitch, sine_table const &sines);

/// Original keypad positions, target selection and helmet-sight head tracking.
class cockpit_views {
public:
  cockpit_views(address_space &state, sine_table const &sines, bool october = false);
  std::function<uint32_t(vector3i const &)> nearest_airport = [](vector3i const &){return 0;};
  std::function<void(uint32_t, uint32_t)> reference;
  void select(int key);
  void follow();
private:
  address_space &e;
  sine_table const &sines;
  bool october;
  angle_table atans;
  uint32_t nearest_aircraft(uint32_t actor) const;
};

} // namespace flanker::detail
