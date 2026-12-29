"""The PoE2 client release that the 1.0 development data follows."""

import os
from pathlib import Path


# Match plugin/build.bat: the selected root contains both build/ and package/.
TRIAL_BUILD = Path(os.environ.get("POE_PLUGIN_BUILD_ROOT") or "G:/skyrim-build/SkyrimPoE") / "build"

CLIENT_VERSION = "1.0.1"
CLIENT_TAG = f"poe2_production/tags/{CLIENT_VERSION}"
CLIENT_GAME = Path(f"G:/poe/ggpk/out-{CLIENT_VERSION}")

# PoB 0.25.0 exported its data from this older release.
POB_CLIENT_VERSION = "1.0.0"
POB_CLIENT_GAME = Path("G:/poe/ggpk/out-1.0")
