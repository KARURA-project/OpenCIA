#!/bin/sh
# Build a new flat repository locally. Publish the directory separately.
set -eu
if [ "$#" -lt 3 ]; then
    echo "usage: $0 NEW_DIRECTORY SIGNING_FINGERPRINT PACKAGE.deb [...]" >&2
    exit 2
fi
dest=$1
key=$2
shift 2
mkdir -- "$dest"
for deb do
    test "$(dpkg-deb -f "$deb" Package)" = opencia
    cp -- "$deb" "$dest/"
done
cd "$dest"
dpkg-scanpackages --multiversion . /dev/null > Packages
gzip -n -c Packages > Packages.gz
{
    echo 'Origin: KARURA'
    echo 'Label: openCIA'
    echo "Date: $(LC_ALL=C date -Ru)"
    printf 'Architectures:'
    for deb in ./*.deb; do
        dpkg-deb -f "$deb" Architecture
    done | sort -u | while read -r arch; do
        printf ' %s' "$arch"
    done
    echo
    echo 'SHA256:'
    for file in Packages Packages.gz; do
        printf ' %s %s %s\n' "$(sha256sum "$file" | cut -d' ' -f1)" "$(wc -c < "$file")" "$file"
    done
} > Release
gpg --export "$key" > opencia.gpg
test -s opencia.gpg
gpg --local-user "$key" --digest-algo SHA256 --clearsign -o InRelease Release
gpgv --keyring ./opencia.gpg InRelease
