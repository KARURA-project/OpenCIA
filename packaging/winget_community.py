"""Create the three WinGet community manifests for a reviewed Windows ZIP."""
import argparse
import hashlib
from pathlib import Path
import zipfile

from manifests import BASE, VERSION
from preflight import check_home_paths


def write_manifests(archive, output):
    check_home_paths(archive)
    if archive.name != f"opencia-{VERSION}-winget-x64.zip":
        raise ValueError("Use the WinGet bundle with a link-aware launcher")
    with zipfile.ZipFile(archive) as bundle:
        for name in ("opencia_cli.exe", "bin/opencia_cli.exe", "bin/opencv_world510.dll",
                     "LICENSE", "licenses/OpenCV-LICENSE"):
            if not bundle.getinfo(name).file_size:
                raise ValueError(f"Empty {name}")
        if not any(i.filename.startswith("licenses/third-party/") and i.file_size
                   for i in bundle.infolist()):
            raise ValueError("Missing third-party notices")
    digest = hashlib.sha256(archive.read_bytes()).hexdigest().upper()
    package = "KARURA.OpenCIA"
    folder = output / "manifests/k/KARURA/OpenCIA" / VERSION
    folder.mkdir(parents=True, exist_ok=False)

    def write(kind, suffix, body):
        schema = f"https://aka.ms/winget-manifest.{kind}.1.28.0.schema.json"
        (folder / f"{package}{suffix}.yaml").write_text(
            f"# yaml-language-server: $schema={schema}\n\n"
            f"PackageIdentifier: {package}\nPackageVersion: {VERSION}\n"
            f"{body}ManifestType: {kind}\nManifestVersion: 1.28.0\n",
            encoding="utf-8", newline="\n")

    write("version", "", "DefaultLocale: en-US\n")
    write("defaultLocale", ".locale.en-US", f"""PackageLocale: en-US
Publisher: KARURA
PublisherUrl: https://github.com/KARURA-project
PackageName: OpenCIA
PackageUrl: https://github.com/KARURA-project/OpenCIA
License: MIT
LicenseUrl: https://github.com/KARURA-project/OpenCIA/blob/v{VERSION}/LICENSE
ShortDescription: Detect colored markers and shapes in images with OpenCV.
ReleaseNotesUrl: https://github.com/KARURA-project/OpenCIA/releases/tag/v{VERSION}
""")
    dependencies = """Dependencies:
  PackageDependencies:
    - PackageIdentifier: Microsoft.VCRedist.2015+.x64
"""
    write("installer", ".installer", f"""InstallerType: zip
NestedInstallerType: portable
NestedInstallerFiles:
  - RelativeFilePath: opencia_cli.exe
    PortableCommandAlias: opencia_cli
Commands:
  - opencia_cli
{dependencies}Installers:
  - Architecture: x64
    InstallerUrl: {BASE}/{archive.name}
    InstallerSha256: {digest}
""")
    print(folder)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    write_manifests(args.archive, args.output)
