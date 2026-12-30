"""Run with python3 packaging/test_privacy.py."""
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

import preflight


class PrivacyTest(unittest.TestCase):
    def test_neutral_path(self):
        with tempfile.TemporaryDirectory() as temp:
            artifact = Path(temp) / "test.zip"
            with zipfile.ZipFile(artifact, "w") as archive:
                archive.writestr("cli.exe", b"/build/src/color.cpp")
            preflight.check_home_paths(artifact)

    def test_reject_home_paths_before_staging(self):
        for ext, payload in [
            ("zip", b"/Users/example/build/src/color.cpp"),
            ("whl", b"/home/example/source.cpp"),
            ("whl", b"/private/var/folders/xy/example/T/build/lib"),
            ("zip", r"C:\Users\example\src".encode("utf-16le")),
        ]:
            with self.subTest(ext=ext), tempfile.TemporaryDirectory() as temp:
                artifact = Path(temp) / f"opencia-{preflight.VERSION}.{ext}"
                with zipfile.ZipFile(artifact, "w", zipfile.ZIP_DEFLATED) as archive:
                    archive.writestr("lib.dll", b"\x00" * 65535 + payload)
                with (
                    patch.object(preflight, "git", return_value=""),
                    patch.object(preflight, "generate"),
                    patch("shutil.which", return_value="syft"),
                    patch("subprocess.run", side_effect=AssertionError("Reached SBOM generation")),
                ):
                    with self.assertRaisesRegex(SystemExit, "home path"):
                        preflight.stage(Path(temp) / "stage", [artifact])


if __name__ == "__main__":
    unittest.main()
