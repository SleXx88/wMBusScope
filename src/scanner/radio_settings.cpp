#include "radio_settings.h"

#include <Preferences.h>

#include "radio/driver.h"

namespace scanner {

static constexpr uint8_t kVersion = 1;

RadioSettings loadRadioSettings() {
  RadioSettings s{&radio::defaultProfile(), true};
  Preferences p;
  if (!p.begin("ms_radio", true)) return s;
  if (p.getUChar("ver", 0) == kVersion) {
    char id[16] = {0};
    p.getString("profile", id, sizeof(id));
    const radio::ProfileParams* prof = radio::findProfile(id);
    // invalid or not receivable by this board's chip -> default
    if (prof && prof->implemented && radio::boardDriver().supports(*prof)) s.profile = prof;
    s.autostart = p.getBool("autostart", true);
  }
  p.end();
  return s;
}

bool saveRadioSettings(const RadioSettings& s) {
  if (s.profile == nullptr || !s.profile->implemented) return false;
  Preferences p;
  if (!p.begin("ms_radio", false)) return false;
  bool ok = p.putUChar("ver", kVersion) == 1;
  ok = ok && p.putString("profile", s.profile->id) > 0;
  ok = ok && p.putBool("autostart", s.autostart) == 1;
  p.end();
  return ok;
}

}  // namespace scanner
