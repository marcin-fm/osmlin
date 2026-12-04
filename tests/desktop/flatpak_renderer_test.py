#!/usr/bin/env python3
"""Guard the architecture-independent desktop OpenGL Flatpak configuration."""

import json
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[2]


class FlatpakRendererTest(unittest.TestCase):
    def test_desktop_gl_for_both_architectures(self):
        manifest = json.loads(
            (ROOT / "packaging/flatpak/io.github.marcin_fm.osmlin.json").read_text()
        )
        modules = {module["name"]: module for module in manifest["modules"]}
        self.assertNotIn("only-arches", modules["glu"])
        self.assertNotIn("skip-arches", modules["glu"])
        osmlin = modules["osmlin"]
        self.assertNotIn("arch", osmlin.get("build-options", {}))
        configure = [
            command for command in osmlin["build-commands"]
            if command.startswith("cmake -S ")
        ]
        self.assertEqual(len(configure), 1)
        self.assertIn("-DOSMLIN_USE_GLES=OFF", configure[0])


if __name__ == "__main__":
    unittest.main()
