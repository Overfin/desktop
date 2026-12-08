#!/bin/sh
# Builds the .deb in a Debian or Ubuntu container, from the repo's root:
#   packaging/build-deb.sh VERSION SUFFIX OUT
# SUFFIX names the release (deb13, ubuntu24.04): one package per release.
set -eu
version=$1 suffix=$2
mkdir -p "$3"
out=$(cd "$3" && pwd)
export DEBIAN_FRONTEND=noninteractive
apt-get update -q
apt-get install -y -q --no-install-recommends build-essential devscripts equivs
work=$(mktemp -d)
cp -r . "$work/src"
cd "$work/src"
rm -rf debian build nob nob.old
cp -r packaging/debian debian
cat > debian/changelog <<END
overfin-desktop ($version-1~$suffix) unstable; urgency=medium

  * Overfin for desktop $version.

 -- $(sed -n 's/^Maintainer: //p' debian/control)  $(date -R)
END
mk-build-deps -i -r -t "apt-get -y -q --no-install-recommends" debian/control
dpkg-buildpackage -b -us -uc
mkdir -p "$out"
cp ../overfin-desktop_"$version"-1~"$suffix"_*.deb "$out"/
