#!/usr/bin/env python3
"""Takes Safari's own pictures out of your copy of an installer, for Expedition to
wear on this computer. None of them come with Expedition.

    ./artwork.py "/path/to/Install OS X Mavericks.app"      or its InstallESD.dmg
    ./artwork.py "/path/to/Install macOS Mojave.app"        or a disk image of it
    ./artwork.py remove

Mavericks' pictures are for the designs Mavericks and Mountain Lion, Mojave's for
its own; both can be there. With Darwinism or Mavernix this isn't needed once
their Theme Installer has made a theme with Safari's pictures. Only pictures are
copied, and nothing in the installer is run or changed. While it works, it needs
free space: 2 GB, or 12 GB for Mojave.
"""

import json
import lzma
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

DATA = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share")
TARGET = DATA / "Darwinism/Expedition/Artwork"
CACHE = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache")
FOLDERS = [
    "Applications/Safari.app/Contents/Resources",
    "System/Library/PrivateFrameworks/Safari.framework/Versions/A/Resources",
]
PROGRAMS = {"7z": "7zip", "pdftocairo": "poppler-utils", "cpio": "cpio"}

# "AW" and "IW" stand for the active and the inactive window.
TAB_PARTS = [
    "ActiveTabClose", "ActiveTabClosePressed", "ActiveTabCloseRollover", "ActiveTabFill", "ActiveTabLeftCap",
    "ActiveTabRightCap", "InactiveTabBG", "InactiveTabClose", "InactiveTabClosePressed", "InactiveTabCloseRollover",
    "InactiveTabLeftCap", "InactiveTabRightCap",
]
PICTURES = [f"{window} {part}" for window in ("AW", "IW") for part in TAB_PARTS] + [
    "AW Pulled ActiveTabCenterFill", "AW Pulled ActiveTabLeftCap", "AW Pulled ActiveTabRightCap",
    "UnifiedFieldAWStretch", "UnifiedFieldAWCapRight", "UnifiedFieldIWStretch", "UnifiedFieldIWCapRight",
    "AddBookmarkMenuItemIcon", "OneStepBookmarkingAW", "OneStepBookmarkingAWPressed", "OneStepBookmarkingIW", "OneStepBookmarkingIWPressed",
    "OneStepBookmarkingUnifiedFieldAWCapLeft", "OneStepBookmarkingUnifiedFieldIWCapLeft",
    "AW SingleTabAddButton", "AW SingleTabAddButtonPressed", "IW SingleTabAddButton",
    "FluidProgressFillStretch", "ProgressFillStretch",
    "SB_BookmarksFavIconBase", "SB_BookmarksFolder", "SB_NewFolder", "SB_TabIconBookmarks", "SB_TabIconReadingList",
    "SnapshotPlaceholderCompass", "SnapshotPlaceholderGradient",
    "ErrorPageBackgroundTile", "ErrorPageCompass",
    "ExtensionsPrefIcon32", "SecurityPreferences", "TabsPreferences",
] + [f"Reader{state}{part}" for state in ("Active", "Available", "Disabled", "DisabledInactive", "Pressed")
     for part in ("CapLeft", "Stretch", "CapRight")]
DRAWINGS = [
    "AddTab", "CertButtonLock", "ReadingList-GlassesSmall", "SearchMagGlassTemplate", "ToolbarBookmarksTemplate",
    "ToolbarDownloadsTemplate", "ToolbarNewTabTemplate", "TopSitesTemplate",
    "VisualTabs",
]


# Mojave keeps its pictures in a catalog.
CATALOG = "Applications/Safari.app/Contents/Resources/Assets.car"
MOJAVE = [
    "ExtensionsPreferences", "NotificationsPreferences", "PrivacyPreferences", "RefreshButton",
    "SB_BookmarksFavoriteIcon", "SB_BookmarksFolderOutline", "SB_ModernTabIconBookmarks",
    "SB_ModernTabIconReadingList", "SearchMagGlassTemplate", "SearchPreferences", "SecurityPreferences",
    "SmartSearchFieldLock", "StopButton", "TabCloseButton", "TabsPreferences", "ToolbarButtonTabOverviewTemplate",
    "ToolbarDownloadsArrowTemplate", "TopSitesButtonTemplate", "kit_share", "kit_tabBar_addTab",
]


def fail(text):
    sys.exit(f"artwork.py: {text}")


def installer_image(source):
    inside = source / "Contents/SharedSupport/InstallESD.dmg"
    image = inside if source.is_dir() else source
    if not image.is_file():
        fail(f"there is no installer at {source}")
    return image


def members(image):
    """The paths of all files in a disk image."""
    listing = subprocess.run(["7z", "l", "-ba", "-slt", str(image)], capture_output=True, text=True, errors="replace")
    if listing.returncode != 0:
        fail(f"7-Zip can't read {image.name}")
    return [line[len("Path = "):] for line in listing.stdout.splitlines() if line.startswith("Path = ")]


def take(image, paths, folder):
    """Takes files out of a disk image, without their extended attributes."""
    listed = folder.with_suffix(".txt")
    listed.write_text("\n".join(paths) + "\n")
    subprocess.run(["7z", "x", "-y", "-sns-", "-bso0", "-bsp0", f"-o{folder}", str(image), f"@{listed}"], check=False)


def taken(work, image, name):
    """Takes the file called NAME out of a disk image, or returns None."""
    path = next((path for path in members(image) if Path(path).name == name), None)
    if not path:
        return None
    print(f"Taking {name} out, which takes a while...", flush=True)
    folder = work / f"from-{image.name}"
    take(image, [path], folder)
    if not (folder / path).is_file():
        fail(f"{name} could not be taken out of {image.name}. Is there enough free space?")
    return folder / path


def safari_files(work, disk):
    """Unpacks Mavericks' pictures and returns the folder that stands for the disk
    they were on. Safari comes with the small system the installer starts from."""
    print("Looking for Safari's pictures...", flush=True)
    names = {name + ending for name in PICTURES for ending in (".png", "@2x.png")} | {f"{n}.pdf" for n in DRAWINGS}
    # Paths start with the volume's name.
    wanted = [path for path in members(disk) if Path(path).name in names
              and str(Path(path).parent).partition("/")[2] in FOLDERS]
    if not wanted:
        fail("Safari's pictures aren't in there. It has to be the installer of OS X Mavericks or macOS Mojave.")
    take(disk, wanted, work / "safari")
    return work / "safari" / wanted[0].partition("/")[0]


def unpack_payload(source, target):
    """Undoes "pbzx": pieces, each with its flags and length, that are packed with
    xz or not at all."""
    def exactly(count):
        data = source.read(count)
        return data if len(data) == count else None

    if (source.read(12) or b"")[:4] != b"pbzx":
        fail("the package is packed in a way this program doesn't know.")
    while header := exactly(16):
        piece = exactly(int.from_bytes(header[8:], "big"))
        if piece is None:
            fail("the package is damaged or incomplete.")
        target.write(lzma.decompress(piece) if piece.startswith(b"\xfd7zXZ\0") else piece)


def catalog_file(work, package):
    """Mojave's catalog of pictures, out of the package with most of the system."""
    print("Looking for Safari's pictures, which takes some minutes...", flush=True)
    root = work / "mojave"
    root.mkdir()
    read = subprocess.Popen(["7z", "x", "-txar", "-so", str(package), "Payload"],
                            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    unpack = subprocess.Popen(["cpio", "--extract", "--make-directories", "--no-absolute-filenames", "--quiet",
                               f"./{CATALOG}", CATALOG], stdin=subprocess.PIPE, cwd=root, stderr=subprocess.DEVNULL)
    try:
        unpack_payload(read.stdout, unpack.stdin)
        unpack.stdin.close()
    except BrokenPipeError:
        pass  # cpio has what it wants
    finally:
        read.kill()
    unpack.wait()
    read.wait()
    if not (root / CATALOG).is_file():
        fail("Safari's pictures aren't in there. It has to be the installer of macOS 10.14 Mojave.")
    return root / CATALOG


def keep_catalog_pictures(catalog, work, target):
    """Writes the pictures in use, those for the dark appearance with "-dark"."""
    try:
        from PIL import Image
    except ImportError:
        fail("please install: python3-pillow (python-pillow on Arch)")
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(Path(__file__).resolve().parent / "tools"))
    import carfile

    # Drawings have no size of their own: all are made for sharp screens, and
    # halved for the others.
    render = carfile.render_pdf_bytes
    carfile.render_pdf_bytes = lambda data, scale_hint=1: render(data, 2)
    decoded = work / "catalog"
    carfile.decode(catalog, decoded)
    found = set()
    for entry in json.loads((decoded / "index.json").read_text())["renditions"]:
        source = Path(entry.get("source_name") or "").name
        for ending in (".pdf", ".png", "@1x", "@2x", "@3x"):
            source = source.removesuffix(ending)
        drawing = entry.get("kind") == "pdf"
        if source not in MOJAVE or not entry.get("file") or not (drawing or entry.get("scale") in (1, 2)):
            continue
        name = source + ("-dark" if "Dark" in (entry.get("appearance") or "") else "")
        with Image.open(decoded / entry["file"]) as picture:
            picture = picture.convert("RGBA")
        sizes = {"@2x" if drawing or entry["scale"] == 2 else "": picture}
        if drawing:
            sizes[""] = picture.resize((max(1, picture.width // 2), max(1, picture.height // 2)), Image.LANCZOS)
        for ending, image in sizes.items():
            path = target / f"{name}{ending}.png"
            if not path.exists():
                image.save(path)
        found.add(source)
    return sorted(set(MOJAVE) - found)


def find(root, name):
    for folder in FOLDERS:
        path = root / folder / name
        if path.is_file() and not path.is_symlink():
            return path
    return None


def keep_pictures(root, target):
    """Copies the pictures in use, and turns drawings into pictures of both sizes."""
    missing = []
    for name in PICTURES:
        found = [find(root, name + ending) for ending in (".png", "@2x.png")]
        for path in filter(None, found):
            shutil.copyfile(path, target / path.name)
        if not any(found):
            missing.append(name)
    for name in DRAWINGS:
        path = find(root, name + ".pdf")
        if not path:
            missing.append(name)
            continue
        for ending, dots in (("", 72), ("@2x", 144)):
            subprocess.run(["pdftocairo", "-png", "-transp", "-singlefile", "-r", str(dots), str(path),
                            str(target / (name + ending))], stderr=subprocess.DEVNULL, check=False)
    return missing


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    if sys.argv[1] == "remove":
        shutil.rmtree(TARGET, ignore_errors=True)
        print("Removed. Expedition draws its own pictures from the next start on.")
        return
    lacking = [package for program, package in PROGRAMS.items() if not shutil.which(program)]
    if lacking:
        fail("please install: " + " ".join(lacking))
    image = installer_image(Path(sys.argv[1]).expanduser().resolve())
    # Not in /tmp, which often is memory.
    CACHE.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=CACHE, prefix="expedition-artwork-") as folder:
        work = Path(folder)
        print("Looking into the installer...", flush=True)
        # Mojave's has a BaseSystem.dmg beside it, but Safari's pictures are in a package.
        image = taken(work, image, "InstallESD.dmg") or image
        done = work / "Artwork"
        done.mkdir()
        package = taken(work, image, "Core.pkg")
        if package:
            if work in image.parents:
                image.unlink()  # makes room
            target = TARGET / "Mojave"
            missing = keep_catalog_pictures(catalog_file(work, package), work, done)
        else:
            system = taken(work, image, "BaseSystem.dmg")
            if not system:
                fail(f"{image.name} is not the installer of OS X Mavericks or macOS Mojave.")
            target = TARGET
            missing = keep_pictures(safari_files(work, system), done)
        pictures = sorted(done.iterdir())
        if not pictures:
            fail("Safari's pictures could not be taken out of the installer.")
        target.mkdir(parents=True, exist_ok=True)
        for old in target.glob("*.png"):
            old.unlink()
        for picture in pictures:
            shutil.copyfile(picture, target / picture.name)
    print(f"Done: {len(pictures)} pictures in {target}")
    if missing:
        print("Not found: " + ", ".join(missing))
    print("Quit Expedition and start it again to see them.")


if __name__ == "__main__":
    main()
