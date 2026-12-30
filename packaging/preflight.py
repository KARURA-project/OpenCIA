"""Stage a reviewed commit, artifact SBOMs and checksums locally. Never publish."""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import zipfile
from pathlib import Path

from manifests import generate, ROOT, VERSION


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()


def check_home_paths(path):
    """Scan decompressed ZIP and wheel entries, including Windows wide strings."""
    prefixes = ("/users/", "/home/", "/var/folders/", "\\users\\")
    markers = tuple(prefix.encode(codec) for prefix in prefixes
                    for codec in ("ascii", "utf-16le"))
    overlap = max(map(len, markers)) - 1
    with zipfile.ZipFile(path) as archive:
        for entry in archive.infolist():
            tail = entry.filename.lower().encode()
            with archive.open(entry) as stream:
                while True:
                    chunk = stream.read(65536)
                    data = tail + chunk.lower()
                    if any(marker in data for marker in markers):
                        raise SystemExit(f"Possible home path or per-user temporary path in {path.name}. "
                                         "Rebuild in a neutral directory before staging.")
                    if not chunk:
                        break
                    tail = data[-overlap:]


def stage(output, inputs):
    if git("status", "--porcelain", "--untracked-files=normal"):
        raise SystemExit("Commit or set aside local changes before staging a source archive.")
    if not shutil.which("syft"):
        raise SystemExit("Install Syft first.")
    for item in inputs:
        if item.suffix in (".zip", ".whl"):
            check_home_paths(item)
    revision = git("rev-parse", "HEAD")
    output.mkdir(parents=True, exist_ok=False)
    base = f"opencia-{VERSION}"
    source = output / (base + ".tar.gz")
    git("archive", "--prefix", base + "/", "-o", str(source), revision)
    generate("brew", source, output, False)
    (output / "REVISION").write_text(revision + "\n")
    # Create both formats from the same reviewed revision. The source includes
    # synthetic private-path test cases, so keep it distinct from input binaries.
    source_zip = output / (base + "-source.zip")
    git("archive", "--format=zip", "--prefix", base + "/", "-o", str(source_zip), revision)
    artifacts = [source, source_zip]
    for item in inputs:
        pattern = rf"opencia(?:[-_]cli)?[-_]{re.escape(VERSION)}(?:[-_][a-zA-Z0-9_.-]+)?\.(?:deb|zip|crate|whl|tar\.gz)"
        if not item.is_file() or not re.fullmatch(pattern, item.name):
            raise SystemExit(f"Expected an openCIA artifact: {item}")
        if (output / item.name).exists():
            raise SystemExit(f"Check version or duplicate filename: {item}")
        copied = Path(shutil.copyfile(item, output / item.name))
        if item.name.endswith("-windows-x64.zip"):
            generate("winget", copied, output, False)
        artifacts.append(copied)

    for artifact in artifacts:
        report = artifact.name + ".cdx.json"
        subprocess.run(["syft", "scan", "file:" + artifact.name, "--source-name",
                        artifact.name, "--source-version", VERSION, "-o",
                        "cyclonedx-json=" + report], cwd=output, check=True,
                       env={**os.environ, "SYFT_CHECK_FOR_APP_UPDATE": "false"})
        bom = json.loads((output / report).read_text())
        if bom.get("bomFormat") != "CycloneDX":
            raise RuntimeError(f"Invalid SBOM for {artifact.name}")
        print(f"{artifact.name}: {len(bom.get('components', []))} catalogued components")

    lines = []
    for path in sorted(output.rglob("*")):
        if path.is_file():
            digest = hashlib.sha256(path.read_bytes()).hexdigest()
            lines.append(f"{digest}  {path.relative_to(output).as_posix()}\n")
    (output / "SHA256SUMS").write_bytes("".join(lines).encode())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new directory")
    parser.add_argument("inputs", type=Path, nargs="*")
    args = parser.parse_args()
    stage(args.output.resolve(), args.inputs)
