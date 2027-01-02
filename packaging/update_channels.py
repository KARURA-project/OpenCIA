"""Prepare the latest stable release for review. Only --submit writes to GitHub."""
import argparse
import base64
from email.utils import formatdate
import gzip
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

from manifests import VERSION, generate
from winget_community import write_manifests

REPO = "KARURA-project/OpenCIA"
TAG = f"v{VERSION}"
KEY = "771818B28497D45C615ADE917163D56690DA1F76"


def run(*args, data=None):
    return subprocess.check_output(args, text=True, input=data).strip()


def api(path, **payload):
    if payload:
        return json.loads(run("gh", "api", path, "--input", "-", data=json.dumps(payload)))
    return json.loads(run("gh", "api", path))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def control(path):
    if shutil.which("dpkg-deb"):
        return run("dpkg-deb", "-f", path)
    return run("docker", "run", "--rm", "--network=none", "-v",
               f"{path.parent.resolve()}:/deb:ro", "ubuntu:24.04",
               "dpkg-deb", "-f", "/deb/" + path.name)


def apt_index(folder):
    entries = []
    for arch in ("amd64", "arm64"):
        deb = folder / f"opencia_{VERSION}_{arch}.deb"
        fields = control(deb)
        for field in ["Package: opencia", f"Architecture: {arch}", f"Version: {VERSION}"]:
            if field not in fields.splitlines():
                raise ValueError(f"{deb} does not declare {field}")
        entries.append(f"{fields}\nFilename: ./{deb.name}\nSize: {deb.stat().st_size}\n"
                       f"SHA256: {digest(deb)}\n\n")
    packages = "".join(entries).encode()
    (folder / "Packages").write_bytes(packages)
    (folder / "Packages.gz").write_bytes(gzip.compress(packages, mtime=0))
    release = ("Origin: KARURA\nLabel: OpenCIA\n"
               f"Date: {formatdate(usegmt=True)}\nArchitectures: amd64 arm64\nSHA256:\n")
    for name in ("Packages", "Packages.gz"):
        path = folder / name
        release += f" {digest(path)} {path.stat().st_size} {name}\n"
    (folder / "Release").write_text(release)


def prepare(dest):
    dest.mkdir(parents=True)
    noble = dest / "apt/noble"
    noble.mkdir(parents=True)
    with tempfile.TemporaryDirectory() as temp:
        src = Path(temp)
        source = src / f"opencia-{VERSION}.tar.gz"
        bundle = src / f"opencia-{VERSION}-winget-x64.zip"
        files = [source, bundle, src / "opencia.rb",
                 *(src / f"opencia_{VERSION}_{arch}.deb" for arch in ("amd64", "arm64"))]
        run("gh", "release", "download", TAG, "-R", REPO, "-D", src, "-p", "SHA256SUMS",
            *(arg for f in files for arg in ("-p", f.name)))
        sums = (src / "SHA256SUMS").read_text().splitlines()
        for path in files:
            if f"{digest(path)}  {path.name}" not in sums:
                raise ValueError(f"Checksum mismatch for {path.name}")
        generate("brew", source, dest / "brew", False)
        if digest(dest / "brew/Formula/opencia.rb") != digest(src / "opencia.rb"):
            raise ValueError("Published formula differs from generated formula")
        write_manifests(bundle, dest / "winget")
        for deb in src.glob("*.deb"):
            shutil.copyfile(deb, noble / deb.name)
        apt_index(noble)


def sign(folder):
    keyring = folder / "opencia.gpg"
    run("gpg", "--output", keyring, "--export", KEY)
    run("gpg", "--local-user", KEY, "--digest-algo", "SHA256",
        "--clearsign", "-o", folder / "InRelease", folder / "Release")
    run("gpgv", "--keyring", keyring.resolve(), folder / "InRelease")


def propose(folder, upstream, branch, fork=None):
    repo = fork or upstream
    base = f"repos/{upstream}"
    git = f"repos/{repo}/git"
    title = f"Update KARURA.OpenCIA to {VERSION}"
    head = f"opencia-{VERSION}"
    owner = repo.split("/")[0]
    existing = api(f"{base}/pulls?state=all&head={owner}:{head}&base={branch}")
    if existing:
        print(existing[0]["html_url"])
        return
    parent = api(f"{base}/git/ref/heads/{branch}")["object"]["sha"]
    tree = api(f"{base}/git/commits/{parent}")["tree"]["sha"]
    items = []
    for file in sorted(folder.rglob("*")):
        if file.is_file():
            blob = api(f"{git}/blobs", encoding="base64",
                       content=base64.b64encode(file.read_bytes()).decode())
            items.append(dict(path=file.relative_to(folder).as_posix(),
                              mode="100644", type="blob", sha=blob["sha"]))
    updated = api(f"{git}/trees", base_tree=tree, tree=items)["sha"]
    if updated == tree:
        print(f"{upstream} already matches {TAG}")
        return
    commit = api(f"{git}/commits", message=title, tree=updated, parents=[parent])
    api(f"{git}/refs", ref=f"refs/heads/{head}", sha=commit["sha"])
    pr = api(f"{base}/pulls", title=title, head=f"{owner}:{head}" if fork else head,
             base=branch, body=f"Release https://github.com/{REPO}/releases/tag/{TAG}")
    print(pr["html_url"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--submit", action="store_true")
    args = parser.parse_args()
    if api(f"repos/{REPO}/releases/latest")["tag_name"] != TAG:
        parser.error(f"Check out the latest stable release before running this tool ({TAG})")
    prepare(args.output)
    if args.submit:
        user = api("user")["login"]
        fork = f"{user}/winget-pkgs"
        if api(f"repos/{fork}")["parent"]["full_name"] != "microsoft/winget-pkgs":
            parser.error("Expected a fork of microsoft/winget-pkgs")
        sign(args.output / "apt/noble")
        propose(args.output / "brew", "KARURA-project/homebrew-tap", "main")
        propose(args.output / "apt", "KARURA-project/opencia-apt", "main")
        propose(args.output / "winget", "microsoft/winget-pkgs", "master", fork)


if __name__ == "__main__":
    main()
