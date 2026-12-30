"""Generate local package definitions. No uploads or registry operations."""
import argparse
import hashlib
import re
import tarfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VERSION = re.search(r'kVersionString = "(\d+\.\d+\.\d+)"',
                    (ROOT / "include/opencia/common.hpp").read_text()).group(1)
BASE = f"https://github.com/KARURA-project/OpenCIA/releases/download/v{VERSION}"


def winget(digest, mingw=False):
    dependency = "" if mingw else """Dependencies:
  PackageDependencies:
    - PackageIdentifier: Microsoft.VCRedist.2015+.x64
"""
    return f"""# yaml-language-server: $schema=https://aka.ms/winget-manifest.singleton.1.10.0.schema.json
PackageIdentifier: KARURA.OpenCIA
PackageVersion: "{VERSION}"
PackageLocale: en-US
Publisher: KARURA
PackageName: openCIA
PackageUrl: https://github.com/KARURA-project/OpenCIA
License: MIT
ShortDescription: Detect objects by color and shape with OpenCV.
InstallerType: zip
NestedInstallerType: portable
NestedInstallerFiles:
  - RelativeFilePath: opencia_cli.exe
    PortableCommandAlias: opencia_cli
{dependency}Installers:
  - Architecture: x64
    InstallerUrl: {BASE}/opencia-{VERSION}-windows-x64.zip
    InstallerSha256: "{digest.upper()}"
ManifestType: singleton
ManifestVersion: 1.10.0
"""


def generate(kind, archive, dest, local):
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    if kind == "brew":
        if archive.name != f"opencia-{VERSION}.tar.gz":
            raise ValueError("Expected a versioned openCIA source archive")
        with tarfile.open(archive, "r:gz") as tar:
            prefix = f"opencia-{VERSION}/"
            for item in ("LICENSE", "CMakeLists.txt", "samples/red_markers.jpg"):
                tar.getmember(prefix + item)
            header = tar.extractfile(prefix + "include/opencia/common.hpp").read()
            if f'kVersionString = "{VERSION}"'.encode() not in header:
                raise ValueError("Source version mismatch")
        url = archive.resolve().as_uri() if local else f"{BASE}/{archive.name}"
        template = (ROOT / "packaging/brew/opencia.rb.in").read_text()
        body = template.replace("@URL@", url).replace("@VERSION@", VERSION).replace("@SHA256@", digest)
        target = dest / "Formula/opencia.rb"
    else:
        if local or archive.name != f"opencia-{VERSION}-windows-x64.zip":
            raise ValueError("Expected a versioned Windows ZIP, without --local")
        with zipfile.ZipFile(archive) as z:
            names = z.namelist()
            for item in ("LICENSE", "opencia_cli.exe", "licenses/OpenCV-LICENSE"):
                if not z.getinfo(item).file_size:
                    raise ValueError(f"Empty {item}")
            mingw = any(re.fullmatch(r"libopencv_world\d+\.dll", n) for n in names)
            if mingw:
                for runtime in ("libc++.dll", "libunwind.dll", "libwinpthread-1.dll",
                                "licenses/third-party/LLVM-LICENSE",
                                "licenses/third-party/winpthreads-COPYING"):
                    if not z.getinfo(runtime).file_size:
                        raise ValueError(f"Missing {runtime}")
            if not any(re.fullmatch(r"(?:lib)?opencv_world\d+\.dll", n) for n in names):
                raise ValueError("Missing OpenCV runtime")
            if not any(n.startswith("licenses/third-party/") and z.getinfo(n).file_size for n in names):
                raise ValueError("Missing third-party notices")
        body = winget(digest, mingw)
        target = dest / f"manifests/k/KARURA/OpenCIA/{VERSION}/KARURA.OpenCIA.yaml"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(body, encoding="utf-8")
    print(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kind", choices=["brew", "winget"])
    parser.add_argument("archive", type=Path)
    parser.add_argument("--dest", type=Path, default=Path("out"))
    parser.add_argument("--local", action="store_true", help="Use a file URL to test Homebrew")
    args = parser.parse_args()
    generate(args.kind, args.archive, args.dest, args.local)
