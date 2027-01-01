"""Record the libraries selected by PlatformIO, including transitive dependencies."""

import json
import os
from pathlib import Path

Import("env")

report = os.environ.get("MESHCORE_LIBRARY_REPORT")
if report:
    libraries = sorted({lib.path for lib in env.GetLibBuilders() if lib.is_dependent})
    Path(report).write_text(json.dumps(libraries), encoding="utf-8")
