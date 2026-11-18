"""Bind the OTA image to the build metadata compiled into that exact image."""

from pathlib import Path
import hashlib
import json
import re

Import("env")


def write_manifest(source, target, env):
    image = Path(str(target[0]))
    header = (image.parent / "generated" / "firmware_build.h").read_text(encoding="ascii")
    timestamp = re.search(r'EASYSTEEL_FIRMWARE_BUILD "([^"]+)"', header).group(1)
    manifest = {
        "schemaVersion": 1,
        "build": timestamp,
        "target": "esp32dev",
        "sha256": hashlib.sha256(image.read_bytes()).hexdigest(),
        "size": image.stat().st_size,
    }
    image.with_suffix(".json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", write_manifest)
