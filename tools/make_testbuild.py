"""Builds the files for testers of self-built hardware into dist/test-cc1101/ (and a ZIP of it).

Not a release: one complete image per ESP type (bootloader, partitions, firmware, web interface,
flashed at 0x0, erases all settings), the CLI and docs/TEST_CC1101.md.

    python tools/build_web.py
    python tools/make_testbuild.py
"""
import hashlib, os, shutil

from make_release import ESPTOOL, PIO, PY, ROOT, flash_args, fs_offset, run

ENVS = {"custom_esp32": "wmbusscope-test-esp32.bin", "custom_esp32s3": "wmbusscope-test-esp32s3.bin"}


def main():
    out = os.path.join(ROOT, "dist", "test-cc1101")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    sums = []
    for env, name in ENVS.items():
        print(f"== {env}")
        run([PIO, "run", "-e", env])
        chip, mode, freq, size, images = flash_args(env)
        run([PIO, "run", "-e", env, "-t", "buildfs"])
        images.append((hex(fs_offset(env)), os.path.join(ROOT, ".pio", "build", env, "littlefs.bin")))
        full = os.path.join(out, name)
        run([PY, ESPTOOL, "--chip", chip, "merge_bin", "-o", full, "--flash_mode", mode, "--flash_freq", freq,
             "--flash_size", size] + [x for o, p in images for x in (o, p)])
        data = open(full, "rb").read()
        for o, p in images:  # every part at its place (the bootloader header may be patched)
            part, at = open(p, "rb").read(), int(o, 16)
            skip = 0x1000 if at <= 0x1000 else 0
            if data[at] != part[0] or data[at + skip:at + len(part)] != part[skip:]:
                raise SystemExit(f"{env}: {p} not found at {o}")
        sums.append(f"{hashlib.sha256(data).hexdigest()}  {name}")
        print(f"{len(data):>10}  {name}  ({chip}, {mode}, {freq}, {size})")
    open(os.path.join(out, "SHA256SUMS.txt"), "w", newline="\n").write("\n".join(sums) + "\n")
    shutil.copy(os.path.join(ROOT, "tools", "wmbusscope.py"), out)
    shutil.copy(os.path.join(ROOT, "docs", "TEST_CC1101.md"), out)
    shutil.copy(os.path.join(ROOT, "LICENSE"), out)
    print(shutil.make_archive(out, "zip", os.path.dirname(out), os.path.basename(out)))


if __name__ == "__main__":
    main()
