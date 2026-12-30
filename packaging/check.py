"""Local checks shared by Linux CI and maintainers. Run from the project root."""
import hashlib
import subprocess
import tempfile
import tomllib
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

from manifests import VERSION, generate


def verify():
    versions = [
        tomllib.loads(Path("Cargo.toml").read_text())["package"]["version"],
        tomllib.loads(Path("pyproject.toml").read_text())["project"]["version"],
        ET.parse("package.xml").findtext("version"),
    ]
    if versions != [VERSION] * 3:
        raise ValueError(f"Expected {VERSION}, got {versions}")

    with tempfile.TemporaryDirectory() as temp:
        dest = Path(temp)
        src = dest / f"opencia-{VERSION}.tar.gz"
        subprocess.run(["git", "archive", "--prefix", f"opencia-{VERSION}/",
                        "-o", str(src), "HEAD"], check=True)
        generate("brew", src, dest, False)
        formula = (dest / "Formula/opencia.rb").read_text()
        if hashlib.sha256(src.read_bytes()).hexdigest() not in formula:
            raise ValueError("Wrong source digest")

        # This fixture exercises metadata generation only. It never leaves the test directory.
        fixture = dest / f"opencia-{VERSION}-windows-x64.zip"
        with zipfile.ZipFile(fixture, "w") as archive:
            for name in ("opencia_cli.exe", "opencv_world510.dll", "LICENSE",
                         "licenses/OpenCV-LICENSE", "licenses/third-party/example.txt"):
                archive.writestr(name, "fixture")
        generate("winget", fixture, dest, False)
        manifest = next(dest.rglob("KARURA.OpenCIA.yaml")).read_text()
        if hashlib.sha256(fixture.read_bytes()).hexdigest().upper() not in manifest:
            raise ValueError("Wrong ZIP digest")


if __name__ == "__main__":
    verify()
