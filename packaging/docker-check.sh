#!/bin/sh
# Test a committed tree on Linux. Only the resulting package leaves the container.
set -eu
cd "$(dirname "$0")/.."
platform=${1:-linux/arm64}
image=${2:-ubuntu:24.04}
case "$platform" in linux/amd64|linux/arm64) ;; *) exit 2 ;; esac
case "$image" in ubuntu:24.04|debian:bookworm) ;; *) exit 2 ;; esac
output="$PWD/out/$image-${platform#linux/}"
output=$(printf '%s' "$output" | tr : -)
mkdir -p "$output"
git archive HEAD >"$output/source.tar"
docker run --rm --platform "$platform" -v "$output:/artifacts" "$image" sh -ec '
    export DEBIAN_FRONTEND=noninteractive
    apt-get update
    apt-get install -y --no-install-recommends cmake ninja-build g++ libopencv-dev dpkg-dev file
    mkdir /src && cd /src && tar xf /artifacts/source.tar
    cmake -S . -B build -G Ninja -DOPENCIA_DEB=ON -DCMAKE_INSTALL_PREFIX=/usr
    cmake --build build --parallel 4
    ctest --test-dir build --output-on-failure
    (cd build && cpack -G DEB)
    apt-get install -y ./build/opencia_*.deb
    opencia_cli version
    cmake -S test/consumer -B consumer
    cmake --build consumer
    consumer/consumer samples/red_markers.jpg
    test -s samples/red_markers.jpg.annotated.jpg
    cp build/opencia_*.deb /artifacts/
'
