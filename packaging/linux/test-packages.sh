#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-3.0-or-later
set -euo pipefail

test "$(uname -m)" = "$NATIVE_ARCH"
export DEBIAN_FRONTEND=noninteractive
case "$1:$PACKAGE_FORMAT" in
  build:DEB)
    apt-get update
    apt-get install -y --no-install-recommends build-essential cmake ninja-build pkg-config \
      dpkg-dev file libasio-dev libcurl4-openssl-dev nlohmann-json3-dev
    ;;
  build:RPM)
    dnf install -y gcc-c++ cmake ninja-build pkgconf-pkg-config rpm-build asio-devel libcurl-devel json-devel
    ;;
  test:DEB)
    apt-get update
    apt-get install -y --no-install-recommends /out/*.deb
    apt-get install -y --no-install-recommends cmake g++ pkg-config binutils
    runtime=$(dpkg-deb -f /out/libyl-discord[0-9]*.deb Package)
    test "$(dpkg-deb -f /out/libyl-discord-dev_*.deb Architecture)" = "$(dpkg --print-architecture)"
    test "$(dpkg-deb -f /out/libyl-discord[0-9]*.deb Architecture)" = "$(dpkg --print-architecture)"
    ;;
  test:RPM)
    dnf install -y /out/*.rpm
    dnf install -y cmake gcc-c++ pkgconf-pkg-config binutils
    for package in /out/*.rpm; do
      test "$(rpm -qp --queryformat '%{ARCH}' "$package")" = "$NATIVE_ARCH"
    done
    ;;
  *) exit 2 ;;
esac

if [[ "$1" == build ]]; then
  cmake -S /src -B /tmp/sdk -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
    -DBUILD_SHARED_LIBS=ON -DYL_DISCORD_NATIVE_PACKAGING=ON -DYL_DISCORD_FETCH_ASIO=OFF \
    -DYL_DISCORD_BUILD_EXAMPLES=OFF -DYL_DISCORD_BUILD_TESTS=OFF
  cmake --build /tmp/sdk --parallel 2
  cpack --config /tmp/sdk/CPackConfig.cmake -G "$PACKAGE_FORMAT" -B /out
  exit
fi

cmake -S /src/tests/consumer -B /tmp/consumer
cmake --build /tmp/consumer --parallel 2
/tmp/consumer/consumer
version=$(cat /src/VERSION)
test "$(pkg-config --modversion yl-discord)" = "$version"
if [[ "$version" == 0.* ]]; then soname="$version"; else soname="${version%.*}"; fi
readelf -d /tmp/consumer/consumer | grep -F "libyl_discord.so.$soname"
read -r -a flags <<< "$(pkg-config --cflags --libs yl-discord)"
c++ -std=c++20 -pthread /src/test_package/main.cpp "${flags[@]}" -o /tmp/pkg-config-consumer
/tmp/pkg-config-consumer

if [[ "$PACKAGE_FORMAT" == DEB ]]; then
  apt-get remove -y libyl-discord-dev "$runtime"
else
  dnf remove -y yl-discord-devel yl-discord-libs
fi
test ! -e /usr/include/yl/discord.hpp
if pkg-config --exists yl-discord; then exit 1; fi
