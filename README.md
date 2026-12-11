# Overfin for desktop

The Overfin app for the desktop, the same as [Overfin for Android](https://github.com/Overfin/android)
and [Overfin for webOS](https://github.com/Overfin/webos): the same screens,
looks and texts. It asks for a server's address, checks that it's an Overfin
server, then shows that server's own site. The site comes from the server, so
it updates with it: an app release is only needed when the app's own part
changes.

It's made to be light: the system's own web engine shows the site
(WebKitGTK on Linux), and the video plays in the app's own player (libmpv),
drawn under the page, which leaves its player see-through. Linux comes first;
Windows (WebView2) later.

HDR videos play as they are, without the server converting them. On a
Wayland desktop that manages colours and shows HDR (KDE Plasma with HDR on,
for one), the video has its own surface under the window and reaches the
screen in HDR, up to the brightest the screen shows above its white.
Elsewhere the player maps HDR onto the screen itself, in SDR.

It can hold several servers, each with its own account. With none yet, the
app opens on adding one; otherwise on its list of servers, to open, add or
remove one. Removing a server erases its sign-in and site data from the
computer. A server can be added to the applications menu, with its name and
logo when it has its own branding; that entry opens its own server, in a
window of its own.

Addresses must use https, but for a private network's address written as
such (as `192.168.1.10`, a server's gateway on its LAN) or the computer's own
(`127.0.0.1`, `[::1]`), which may be plain http: the same rules as Overfin for Android.

The window has no title bar: the site goes up to the window's edge, and the
app's controls float over its top: back, a menu (the servers, full screen)
and the window's buttons. A site that makes room for them in its header
(Overfin's, from 0.14.0: `<meta name="overfin-titlebar">`, the room's
height in the CSS variable `--overfin-titlebar-height`) has them over that
room, whose empty space moves the window; over another site they float
over its page. They stay in full screen, and come and go with the player's
controls. F11 is full screen, Esc leaves it; back is also the mouse's
back button, Alt+Left,
and Backspace outside a text field. The window remembers its size, its place
(on X11; Wayland places windows itself) and full screen.

## Install

For Debian 13, Ubuntu 24.04 and 26.04, and Fedora 44 and 45, on x86-64.
Each release's packages are also on the
[releases page](https://github.com/Overfin/desktop/releases).

Debian and Ubuntu:

```
sudo curl -fsSLo /usr/share/keyrings/overfin.gpg https://overfin.github.io/desktop/overfin.gpg
echo "deb [signed-by=/usr/share/keyrings/overfin.gpg] https://overfin.github.io/desktop/apt $(. /etc/os-release; echo $VERSION_CODENAME) main" \
  | sudo tee /etc/apt/sources.list.d/overfin.list
sudo apt update && sudo apt install overfin-desktop
```

Fedora:

```
sudo curl -fsSLo /etc/yum.repos.d/overfin.repo https://overfin.github.io/desktop/overfin.repo
sudo dnf install overfin-desktop
```

On Fedora the app needs [RPM Fusion](https://rpmfusion.org)'s FFmpeg:
Fedora's own leaves out HEVC and decodes H.264 slowly on one core, too slow
for a 4K film. Intel's graphics also need RPM Fusion's video driver to
decode them; for other graphics, see RPM Fusion's
[Multimedia](https://rpmfusion.org/Howto/Multimedia) page.

```
sudo dnf install https://mirrors.rpmfusion.org/free/fedora/rpmfusion-free-release-$(rpm -E %fedora).noarch.rpm \
  https://mirrors.rpmfusion.org/nonfree/fedora/rpmfusion-nonfree-release-$(rpm -E %fedora).noarch.rpm
sudo dnf swap ffmpeg-free ffmpeg --allowerasing
sudo dnf swap libva-intel-media-driver intel-media-driver --allowerasing
```

## Build

With a C and C++ compiler, pkg-config and the development files of GTK 4,
WebKitGTK 6.0, libsoup 3, libmpv, libepoxy, EGL, X11 and Wayland (with
wayland-protocols; HDR needs one that has colour management):

```
cc -o nob nob.c
./nob            # build/overfin-desktop
./nob test       # the shared core's tests
./nob smoke      # the app in a virtual screen (xvfb-run), playing a test file
```

`packaging/` holds the Debian package and the RPM spec; GitHub Actions
builds them for each release in its distribution's container.

## How it's made

Overfin for desktop's maintainer defines its product vision, architecture, security model and engineering rules, and retains authority over design decisions. Claude (Anthropic's AI) writes most of the code within those rules. Claude's commits carry a `Co-Authored-By: Claude` trailer. The code is checked by its automated tests and a smoke test of the app. It hasn't had an independent security review yet.

The build is [nob.h](https://github.com/tsoding/nob.h), by Alexey Kutepov
(public domain or MIT).

## License

Copyright © 2026 The Overfin contributors. Licensed under the [GNU Affero General Public License, version 3](LICENSE) only (AGPL-3.0-only).
The app uses the system's GTK 4, WebKitGTK, libsoup and libmpv (with
FFmpeg), under their own licences, which the app lists under Licenses.
