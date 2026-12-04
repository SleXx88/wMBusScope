#pragma once
// Process-wide application context (single instance, created at boot).

#include "core/system_info.h"

namespace app {

enum class State : uint8_t { Boot, SelfTest, Idle, Scanning, Reconfiguring, Degraded, Maintenance, Error };

const char* toString(State s);

struct Context {
  State state = State::Boot;
  core::HwDiag hw;
  core::HwInventory inv;
  bool safe_mode = false;
};

Context& ctx();

}  // namespace app
