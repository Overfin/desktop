#!/bin/sh
# Builds the .rpm in a Fedora container, from the repo's root:
#   packaging/build-rpm.sh VERSION OUT
# The release is in the file's name already (%{dist}: fc44, fc45).
set -eu
version=$1 out=$2
dnf install -y -q rpm-build rpmdevtools 'dnf-command(builddep)' git-core
top=$(mktemp -d)
mkdir -p "$top/SOURCES" "$top/SPECS"
tar --exclude=./build --exclude=./nob --exclude=./nob.old --exclude=./.git \
    --transform "s,^\.,overfin-desktop-$version," -czf "$top/SOURCES/overfin-desktop-$version.tar.gz" .
# %autochangelog reads git: the spec's changelog is written plainly here.
sed -e '/^%autochangelog/d' packaging/overfin-desktop.spec > "$top/SPECS/overfin-desktop.spec"
printf '* %s The Overfin contributors <contact@overfin.org> - %s-1\n- Overfin for desktop %s.\n' "$(LC_ALL=C date '+%a %b %d %Y')" "$version" "$version" >> "$top/SPECS/overfin-desktop.spec"
dnf builddep -y -q --define "app_version $version" "$top/SPECS/overfin-desktop.spec"
rpmbuild --define "_topdir $top" --define "app_version $version" -bb "$top/SPECS/overfin-desktop.spec"
mkdir -p "$out"
cp "$top"/RPMS/*/overfin-desktop-"$version"-*.rpm "$out"/
