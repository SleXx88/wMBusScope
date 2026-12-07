#include "hwcfg.h"

#include <string.h>
#include <strings.h>

#include <initializer_list>

namespace hwcfg {

const char* toString(Chip c) {
  switch (c) {
    case Chip::None: return "none";
    case Chip::Sx1276: return "SX1276";
    case Chip::Sx1262: return "SX1262";
    case Chip::Cc1101: return "CC1101";
  }
  return "none";
}

bool parseChip(const char* s, Chip& out) {
  if (s == nullptr) return false;
  for (Chip c : {Chip::Sx1276, Chip::Sx1262, Chip::Cc1101}) {
    if (strcasecmp(s, toString(c)) == 0) {
      out = c;
      return true;
    }
  }
  return false;
}

namespace {
constexpr uint8_t kTcxoDv[] = {0, 17, 18, 22, 24, 27, 30, 33};  // index = code
}

bool tcxoCodeFromDecivolt(int dv, uint8_t& code) {
  for (uint8_t i = 0; i < sizeof(kTcxoDv); ++i) {
    if (kTcxoDv[i] == dv) {
      code = i;
      return true;
    }
  }
  return false;
}

int tcxoDecivolt(uint8_t code) { return code < sizeof(kTcxoDv) ? kTcxoDv[code] : 0; }

void clearUnused(RadioConfig& c) {
  const RadioConfig d;
  if (c.chip != Chip::Sx1262) {
    c.busy = d.busy;
    c.tcxo_code = d.tcxo_code;
    c.dio2_rf_switch = d.dio2_rf_switch;
  }
  if (c.chip != Chip::Sx1276) c.tcxo_en = d.tcxo_en;
  if (c.chip == Chip::Cc1101) c.rst = d.rst;
}

void forEachPin(const RadioConfig& c, PinFn fn, void* ctx) {
  if (c.chip == Chip::None) return;
  const struct {
    const char* name;
    int8_t pin;
    bool output;
  } pins[] = {{"sck", c.sck, true},   {"miso", c.miso, false}, {"mosi", c.mosi, true},
              {"cs", c.cs, true},
              {"rst", c.chip == Chip::Cc1101 ? static_cast<int8_t>(-1) : c.rst, true},
              {"irq", c.irq, false},
              {"busy", c.chip == Chip::Sx1262 ? c.busy : static_cast<int8_t>(-1), false},
              {"tcxo_en", c.chip == Chip::Sx1276 ? c.tcxo_en : static_cast<int8_t>(-1), true},
              {"rxen", c.rxen, true}, {"txen", c.txen, true}};
  for (const auto& p : pins)
    if (p.pin >= 0) fn(p.name, p.pin, p.output, ctx);
}

bool usesPin(const RadioConfig& c, int pin) {
  struct Ctx {
    int pin;
    bool hit;
  } x{pin, false};
  forEachPin(
      c, [](const char*, int8_t p, bool, void* v) { auto* k = static_cast<Ctx*>(v); k->hit = k->hit || p == k->pin; }, &x);
  return x.hit;
}

Problem validate(const RadioConfig& c, PinCheck check, void* ctx) {
  if (c.chip != Chip::Sx1276 && c.chip != Chip::Sx1262 && c.chip != Chip::Cc1101)
    return {"chip", -1, "Funkchip wählen: SX1276, SX1262 oder CC1101"};
  const struct {
    const char* name;
    int8_t pin;
    bool needed;
  } need[] = {{"sck", c.sck, true},
              {"miso", c.miso, true},
              {"mosi", c.mosi, true},
              {"cs", c.cs, true},
              {"rst", c.rst, c.chip == Chip::Sx1262},
              {"irq", c.irq, c.chip != Chip::Sx1276},
              {"busy", c.busy, c.chip == Chip::Sx1262}};
  for (const auto& n : need)
    if (n.needed && n.pin < 0) return {n.name, -1, "GPIO fehlt"};
  if (c.tcxo_code >= sizeof(kTcxoDv)) return {"tcxo_v", -1, "Spannung nicht möglich"};

  struct Ctx {
    PinCheck check;
    void* user;
    uint64_t used;
    Problem p;
  } x{check, ctx, 0, {}};
  forEachPin(
      c,
      [](const char* field, int8_t pin, bool output, void* v) {
        auto* k = static_cast<Ctx*>(v);
        if (!k->p.ok()) return;
        if (pin > 63) {
          k->p = {field, pin, "GPIO existiert nicht"};
          return;
        }
        if (k->used & (1ULL << pin)) {
          k->p = {field, pin, "GPIO ist doppelt vergeben"};
          return;
        }
        k->used |= 1ULL << pin;
        if (k->check)
          if (const char* e = k->check(pin, output, k->user)) k->p = {field, pin, e};
      },
      &x);
  return x.p;
}

bool usesPin(const SdConfig& c, int pin) {
  return pin >= 0 && (pin == c.sck || pin == c.miso || pin == c.mosi || pin == c.cs);
}

Problem validate(const SdConfig& c, PinCheck check, void* ctx) {
  if (!c.connected()) return {};
  const struct {
    const char* name;
    int8_t pin;
    bool output;
  } pins[] = {{"sck", c.sck, true}, {"miso", c.miso, false}, {"mosi", c.mosi, true}, {"cs", c.cs, true}};
  uint64_t used = 0;
  for (const auto& p : pins) {
    if (p.pin < 0) return {p.name, -1, "GPIO fehlt"};
    if (p.pin > 63) return {p.name, p.pin, "GPIO existiert nicht"};
    if (used & (1ULL << p.pin)) return {p.name, p.pin, "GPIO ist doppelt vergeben"};
    used |= 1ULL << p.pin;
    if (check)
      if (const char* e = check(p.pin, p.output, ctx)) return {p.name, p.pin, e};
  }
  return {};
}

const char* toString(Phase p) {
  switch (p) {
    case Phase::None: return "none";
    case Phase::Pending: return "pending";
    case Phase::Trying: return "testing";
    case Phase::Failed: return "failed";
  }
  return "none";
}

const char* toString(Reason r) {
  switch (r) {
    case Reason::None: return "none";
    case Reason::NoResponse: return "no_response";
    case Reason::WrongChip: return "wrong_chip";
    case Reason::ReadbackFailed: return "readback_failed";
    case Reason::ResetNoEffect: return "reset_no_effect";
    case Reason::BusyNoSignal: return "busy_no_signal";
    case Reason::IrqNoSignal: return "irq_no_signal";
    case Reason::ChipSetup: return "chip_setup_failed";
    case Reason::Crashed: return "crashed";
    case Reason::Interrupted: return "interrupted";
  }
  return "none";
}

const char* toString(Found f) {
  switch (f) {
    case Found::Unknown: return "unknown";
    case Found::Sx127x: return "SX1276";
    case Found::Sx126x: return "SX1262";
    case Found::Cc1101: return "CC1101";
  }
  return "unknown";
}

bool bootStep(Store& s, bool crash, bool& changed) {
  changed = false;
  Trial& t = s.trial;
  if (t.phase == Phase::Pending) {
    t.phase = Phase::Trying;
    t.attempts = 1;
    changed = true;
    return true;
  }
  if (t.phase != Phase::Trying) return false;
  changed = true;
  if (crash) {
    fail(s, Reason::Crashed);
    return false;
  }
  if (t.attempts >= kMaxAttempts) {
    fail(s, Reason::Interrupted);
    return false;
  }
  t.attempts++;
  return true;
}

void propose(Store& s, const RadioConfig& c) {
  s.candidate = c;
  s.trial = Trial{};
  s.trial.phase = Phase::Pending;
}

void fail(Store& s, Reason r, Found f) {
  s.trial.phase = Phase::Failed;
  s.trial.reason = r;
  s.trial.found = f;
}

void commit(Store& s) {
  s.active = s.candidate;
  s.candidate = RadioConfig{};
  s.trial = Trial{};
}

bool discard(Store& s) {
  if (s.trial.phase != Phase::Failed) return false;
  s.candidate = RadioConfig{};
  s.trial = Trial{};
  return true;
}

}  // namespace hwcfg
