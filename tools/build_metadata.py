"""Generate build metadata shared by physical firmware and host builds."""

from datetime import datetime, timezone
from pathlib import Path

Import("env")

generated = Path(env.subst("$BUILD_DIR")) / "generated"
generated.mkdir(parents=True, exist_ok=True)
timestamp = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
target = "simulator" if env["PIOENV"] in ("simulator", "native") else "esp32dev"
(generated / "firmware_build.h").write_text(
    '#pragma once\n#define EASYSTEEL_FIRMWARE_BUILD "' + timestamp + '"\n'
    '#define EASYSTEEL_FIRMWARE_TARGET "' + target + '"\n',
    encoding="ascii",
)
env.Append(CPPPATH=[str(generated.resolve())])
