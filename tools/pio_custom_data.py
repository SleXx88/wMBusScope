# PlatformIO extra script of the self-built environments: web interface with the
# hardware setup page (tools/build_web.py writes both folders).
import os

Import("env")  # noqa: F821
env.Replace(PROJECT_DATA_DIR=os.path.join(env.subst("$PROJECT_DIR"), "data_custom"))  # noqa: F821
