# PlatformIO extra script (post, all environments): writes
# $BUILD_DIR/flash_args.json with chip, flash mode/frequency/size and the
# images with their offsets, exactly as PlatformIO's own esptool upload would
# write them. tools/make_release.py reads it instead of a dry-run upload, so
# platformio.ini never has to be edited for a release (every edit of
# platformio.ini deletes all build folders, see tools/build_all.py).
import json
import os

Import("env")  # noqa: F821


def flag(flags, name):
    for i, f in enumerate(flags[:-1]):
        if f == name:
            return env.subst(flags[i + 1])  # noqa: F821
    return None


flags = [str(f) for f in env.get("UPLOADERFLAGS", [])]  # noqa: F821
if "write_flash" in flags and flag(flags, "--chip"):
    rest = flags[flags.index("write_flash") + 1:]
    images = []
    i = 0
    while i < len(rest):
        if rest[i].startswith("--"):
            i += 2
        elif rest[i].startswith("-"):
            i += 1
        else:
            images.append([rest[i], env.subst(rest[i + 1])])  # noqa: F821
            i += 2
    images.append([env.subst("$ESP32_APP_OFFSET"), env.subst("$BUILD_DIR/${PROGNAME}.bin")])  # noqa: F821
    info = {
        "chip": flag(flags, "--chip"),
        "flash_mode": flag(flags, "--flash_mode"),
        "flash_freq": flag(flags, "--flash_freq"),
        "flash_size": flag(flags, "--flash_size"),
        "images": sorted(images, key=lambda x: int(x[0], 16)),
    }
    build_dir = env.subst("$BUILD_DIR")  # noqa: F821
    os.makedirs(build_dir, exist_ok=True)
    path = os.path.join(build_dir, "flash_args.json")
    text = json.dumps(info, indent=1)
    if not os.path.exists(path) or open(path, encoding="utf-8").read() != text:
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
