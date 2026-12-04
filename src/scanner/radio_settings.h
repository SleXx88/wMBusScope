#pragma once
// Persistent radio settings (NVS "ms_radio"): saved profile id and autostart.
// Written only on explicit "radio_save" / "scan_autostart".

#include "radio/radio_profiles.h"

namespace scanner {

struct RadioSettings {
  const radio::ProfileParams* profile;
  bool autostart;
};

RadioSettings loadRadioSettings();  // falls back to defaults on any problem
bool saveRadioSettings(const RadioSettings& s);

}  // namespace scanner
