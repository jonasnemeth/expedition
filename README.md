# Expedition

A web browser for Linux that looks and works like the ones on classic Macs. Pages are shown by WebKit or, if you like, by Chromium.

![All tabs at once, in the Mavericks design](docs/tabs.png)

It started as one of the classic apps for [Darwinism](https://github.com/2Epik4u/darwinism) and [Mavernix](https://github.com/Mavernix/mavernix), and wears the design set there: Mountain Lion, Mavericks or Mojave, each with its own toolbar and start page. It follows the setup you pick in Mavernix, your own ones too, with their window buttons and what the green button and a double click on the title bar do. It runs on other desktops too.

This is an early version. Expect rough edges.

## What it can do

- Tabs, and all of them at once as large pages to swipe or drag through (small ones in rows in the Mojave design)
- Bookmarks with folders, a reading list, history, downloads, private windows
- A content blocker that uses the filter lists of uBlock Origin, EasyList and EasyPrivacy, with a switch for each website; also against ads in YouTube videos
- Two engines to choose from, WebKit and Chromium, in the same windows
- A Reader that shows an article by itself (in the Mavericks and Mountain Lion designs)
- Warnings before fraudulent websites and bad certificates, HTTPS wherever a website offers it, and a lockdown mode
- Scrolls as far as Firefox does, with the wheel and the touchpad, or at a speed of your choice
- Tabs that sleep when they haven't been used for a while

Not yet: saved passwords, passkeys, and browser extensions.

## Installing

First, what the build needs. On Fedora:

```sh
sudo dnf install gcc-c++ make cmake qt6-qtbase-devel qt6-qtbase-private-devel
sudo dnf install webkit2gtk4.1-devel qt6-qtsvg-devel wayland-devel
```

On Arch Linux:

```sh
sudo pacman -S --needed base-devel cmake qt6-base qt6-svg
sudo pacman -S --needed webkit2gtk-4.1 wayland
sudo pacman -S --needed gst-plugins-good gst-libav   # for videos
```

To have Chromium to choose as well, also install `qt6-qtwebengine-devel` (Fedora) or `qt6-webengine` (Arch). It's optional, and without it everything runs on WebKit.

Then, on either:

```sh
git clone https://github.com/jonasnemeth/expedition
cd expedition
./build.sh install
```

Run `build.sh` without `sudo`: it installs into `~/.local`. Then start Expedition from the app menu, or with `~/.local/bin/darwinism-expedition`. `./build.sh uninstall` takes it out again; bookmarks and history stay.

Other distributions need WebKitGTK for GTK 3 (`webkit2gtk-4.1`), Qt 6.4 or newer with its private headers, and Wayland's client library.

## WebKit or Chromium

Preferences, Advanced has the choice, if Expedition was built with Chromium. WebKit is the one to begin with: it needs less memory and is closer to Safari. Chromium helps with websites that were only made for Chrome. Changing it restarts Expedition, and your tabs come back.

Bookmarks, history, the blocker and all settings are the same for both. Cookies aren't, so you log in to websites once in each. Chromium is only loaded when it's chosen.

## Safari's own pictures

If you have an installer of OS X Mavericks or macOS Mojave, Expedition can wear the tabs, buttons and icons Safari had there. On Darwinism and Mavernix it takes them from your theme, if the Theme Installer made it with Safari's pictures. Anywhere else, or with an older theme:

```sh
./artwork.py "/path/to/Install OS X Mavericks.app"
./artwork.py "/path/to/Install macOS Mojave.app"
```

Disk images of them work as well. It takes the pictures out of your own copy and keeps them on your computer, in `~/.local/share/Darwinism/Expedition/Artwork`. Those from Mavericks show with the Mavericks and Mountain Lion designs, those from Mojave with Mojave's. `./artwork.py remove` goes back to Expedition's own drawings. It needs `7zip`, `cpio` and `poppler-utils` (`poppler` on Arch), and for Mojave also `python3-pillow` (`python-pillow`) and 12 GB of free space while it works.

## Good to know

- The content blocker is on from the start. It fetches its lists from `ublockorigin.github.io` every four days. Preferences, Extensions turns it off.
- YouTube changes often. When ads in its videos come back, `src/scripts/youtube.js` needs an update; that comes with a new version of Expedition, never from the network.
- The lists of fraudulent websites come from `malware-filter.gitlab.io` twice a day and are searched on your computer, so nobody learns which pages you visit. They know fewer websites than the service Safari and Chrome ask.
- Bookmarks on the start page get their pictures from the websites themselves: Expedition asks each one for it, without cookies, at most once a week until it has one.
- WebKit and Chromium (Qt WebEngine) come from your distribution, and so do their security fixes. Those for Chromium can arrive later than in Chrome. Keep the system up to date.
- On Apple's own graphics chips the processor paints the pages, because Mesa's driver can crash when WebKit paints with it.

These variables help to find out what's wrong:

| Variable | What it does |
|---|---|
| `EXPEDITION_ENGINE=webkit` | Starts with this engine, or with `chromium`, whatever the settings say |
| `EXPEDITION_COPY=1` | Copies each picture of a page into the window instead of giving it a surface of its own |
| `EXPEDITION_SCROLL_LOG=1` | Prints when the fingers moved and when pictures were drawn |
| `EXPEDITION_KEEP_DUMPS=1` | Lets a crashed page leave a core dump |

The tests: `cmake -B build -DBUILD_EXPEDITION_TESTS=ON && cmake --build build && ctest --test-dir build`

## Credits

- The Aqua library in `aqua/` is from [Darwinism](https://github.com/2Epik4u/darwinism) (commit 1cd8c01), where [TJdownchurch](https://github.com/TJdownchurch) made it together with the classic apps. Here it also finds an app's artwork in the theme, and its menus and full screen arrows look a little different.
- The Reader finds articles with Mozilla's [Readability](https://github.com/mozilla/readability) 0.6.0, in `third_party/readability/`, under the Apache License 2.0.
- `tools/` reads Mojave's picture catalogs. It is from Darwinism's Theme Installer; `apple_lzfse.py` is a port of Apple's [lzfse](https://github.com/lzfse/lzfse) and keeps its BSD license.
- The browser was written with help from Claude.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). The two Wayland protocols in `aqua/protocols/` keep their own licenses.

There are no Apple files in here. Expedition is not affiliated with or endorsed by Apple Inc. Mac and macOS are trademarks of Apple Inc.
