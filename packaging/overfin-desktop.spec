# Overfin for desktop, as an RPM. The version comes from the build
# (rpmbuild --define "app_version 0.1.0"), as the release's tag says.
Name:           overfin-desktop
Version:        %{app_version}
Release:        1%{?dist}
Summary:        Overfin's app for the desktop
License:        AGPL-3.0-only
URL:            https://github.com/Overfin/desktop
Source0:        overfin-desktop-%{version}.tar.gz

BuildRequires:  gcc
BuildRequires:  gcc-c++
BuildRequires:  pkgconf-pkg-config
BuildRequires:  pkgconfig(gtk4)
BuildRequires:  pkgconfig(gtk4-wayland)
BuildRequires:  pkgconfig(gtk4-x11)
BuildRequires:  pkgconfig(webkitgtk-6.0)
BuildRequires:  pkgconfig(libsoup-3.0)
BuildRequires:  pkgconfig(mpv)
BuildRequires:  pkgconfig(epoxy)
BuildRequires:  pkgconfig(egl)
BuildRequires:  pkgconfig(x11)
BuildRequires:  pkgconfig(wayland-client)
BuildRequires:  pkgconfig(wayland-egl)
BuildRequires:  pkgconfig(wayland-protocols)
BuildRequires:  pkgconfig(wayland-scanner)
BuildRequires:  desktop-file-utils
BuildRequires:  libappstream-glib

%description
Asks for an Overfin server's address, checks that it's an Overfin server,
then shows that server's own site, the video played by the app (libmpv)
under the page.

%prep
%autosetup

%build
# The app builds with nob (nob.c); rpm's flags pass through the environment.
export CXXFLAGS="%{optflags}" LDFLAGS="%{build_ldflags}"
cc -o nob nob.c
./nob
./nob test

%install
./nob install %{buildroot}

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/io.github.overfin.desktop.desktop
appstream-util validate-relax --nonet %{buildroot}%{_metainfodir}/io.github.overfin.desktop.metainfo.xml

%files
%license LICENSE
%doc README.md
%{_bindir}/overfin-desktop
%{_datadir}/applications/io.github.overfin.desktop.desktop
%{_datadir}/icons/hicolor/scalable/apps/io.github.overfin.desktop.svg
%{_metainfodir}/io.github.overfin.desktop.metainfo.xml

%changelog
%autochangelog
