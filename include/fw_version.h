// Firmware version (semantic versioning, pre-releases "-beta.N").
// Kept out of platformio.ini on purpose: every edit of platformio.ini deletes
// all build folders, and a define in build_flags recompiles framework and
// libraries of every board. Here a version bump only recompiles the files
// that include this header. tools/make_release.py reads the version from here.
#pragma once
#ifndef MS_FW_VERSION
#define MS_FW_VERSION "1.0.0"
#endif
