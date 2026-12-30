"""Assemble the tested LLVM-MinGW x64 CLI and its shared runtimes."""
import argparse
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from manifests import ROOT, VERSION, generate


def bundle(binaries, licenses, dest):
    world, = binaries.glob("libopencv_world[0-9]*.dll")
    files = [binaries / n for n in ("opencia_cli.exe", "libc++.dll",
                                    "libunwind.dll", "libwinpthread-1.dll")]
    files.append(world)
    for file in files:
        with file.open("rb") as stream:
            if stream.read(2) != b"MZ":
                raise ValueError(f"Not an executable: {file}")
            stream.seek(0x3c)
            stream.seek(int.from_bytes(stream.read(4), "little"))
            if stream.read(6) != b"PE\0\0\x64\x86":
                raise ValueError(f"Expected x64 PE: {file}")
    dest.mkdir(parents=True, exist_ok=True)
    output = dest / f"opencia-{VERSION}-windows-x64.zip"
    with zipfile.ZipFile(output, "x", zipfile.ZIP_DEFLATED) as archive:
        archive.write(ROOT / "LICENSE", "LICENSE")
        for file in files:
            archive.write(file, file.name)
        for item in sorted(licenses.rglob("*")):
            if item.is_file():
                archive.write(item, "licenses/" + item.relative_to(licenses).as_posix())
    generate("winget", output, dest, False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binaries", type=Path)
    parser.add_argument("licenses", type=Path)
    parser.add_argument("dest", type=Path)
    args = parser.parse_args()
    bundle(args.binaries, args.licenses, args.dest)
