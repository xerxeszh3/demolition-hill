# SPDX-License-Identifier: GPL-3.0-or-later
"""What package.bat has made, ready to hand out: a zip for everything, and an installer for Windows.

    python unreal/Scripts/release.py 0.2.0 [C:\\path\\to\\ISCC.exe] [--publish]
    python3 unreal/Scripts/release.py 0.2.0 --linux

They end up in build/release/VERSION, with their checksums. ISCC.exe is Inno
Setup's compiler (jrsoftware.org); without it there's no installer, and the
game can't update itself to that version.

A version like 0.4.0-beta.1 is a beta: only who has chosen betas gets it. The
game has to know which it is, so before package.bat, ProjectVersion in
unreal/Config/DefaultGame.ini has to be the same.

--linux takes what package.sh has made, and only makes a zip.

--publish puts them on GitHub with gh, which has to be logged in as somebody
who may; players are offered it from then on.
"""
import hashlib
import pathlib
import re
import shutil
import subprocess
import sys
import zipfile

TOP = pathlib.Path(__file__).resolve().parents[2]
REPO, TAG = "xerxeszh3/demolition-hill", "unreal-v"  # where the game looks: dh/port/updates.hpp
READ_ME = """DEMOLITION HILL, THE UNREAL VERSION {version}
An early test version, for Windows, Steam Deck and Linux.

WINDOWS
With the installer: it's in the Start menu. Without it:
1. Unpack the whole zip, for example onto the desktop.
2. Open DemolitionHill.exe.
It needs Windows 10 or 11 and a graphics card with DirectX 12.
If Windows says "Windows protected your PC": More info, Run anyway.
If it's slow: Settings, Graphics, a lower quality.

STEAM DECK (through Proton; not tried on a real Deck yet)
1. Hold the power button, Switch to Desktop. Download the zip there and unpack it, for example into Documents.
2. In Steam: Games, Add a Non-Steam Game, Browse, and pick DemolitionHill.exe in that folder.
3. Its Properties, Compatibility: tick "Force the use of a specific Steam Play compatibility tool", take the latest Proton.
4. Back to Gaming Mode; it's in the library under Non-Steam. The first start takes longer.
It sets itself up for the Deck. The button with the three dots, Performance, shows the frame rate.

LINUX (through Proton; not tried yet)
Install Steam and do steps 2 and 3 as on the Deck. It needs a graphics card and driver with Vulkan 1.3.
To set it up as on a Deck, for slower PCs, put -steamdeck under Properties, Launch Options.

PLAYING TOGETHER
Everybody needs this same version. The host picks Host a game; the others type the code from the host's lobby.
If Windows asks about the firewall: tick private networks, Allow.

Your career, settings, tracks and mods are in %LOCALAPPDATA%\\DemolitionHill, and stay when you get a newer version.
Who made what is under Credits in the game and in ASSETS.md. The licences are in the LICENSE and LICENCE files.
Source code: https://github.com/xerxeszh3/demolition-hill/tree/unreal-v{version}
"""

READ_ME_LINUX = """DEMOLITION HILL, THE UNREAL VERSION {version}
An early test version, made for Linux: no Proton needed.

1. Unpack the whole zip.
2. Open DemolitionHill.sh, or run it in a terminal: sh DemolitionHill.sh
It needs a graphics card and driver with Vulkan 1.3.
If it's slow: Settings, Graphics, a lower quality, or start it with -steamdeck.

STEAM DECK (not tried on a real one yet)
Unpack it in Desktop Mode, add DemolitionHill.sh to Steam with Add a Non-Steam Game, and leave Proton off.

PLAYING TOGETHER
Everybody needs this same version. The host picks Host a game; the others type the code from the host's lobby.

This version doesn't update itself: get the next one from
https://github.com/xerxeszh3/demolition-hill/releases
Your career, settings, tracks and mods are in ~/.config/Epic/DemolitionHill, and stay when you get a newer version.
Who made what is under Credits in the game and in ASSETS.md. The licences are in the LICENSE and LICENCE files.
Source code: https://github.com/xerxeszh3/demolition-hill/tree/unreal-v{version}
"""


def known_as(ini: pathlib.Path) -> str:
    found = re.search(r"^ProjectVersion=(.*)$", ini.read_text(encoding="utf-8"), re.MULTILINE)
    return found[1].strip() if found else "nothing"


def nameless(game: pathlib.Path) -> None:
    """The compiler leaves the paths it worked in, and with them whose computer it was."""
    who = pathlib.Path.home().name
    instead = "builder".ljust(len(who), "_")[: len(who)]
    for file in sorted(p for p in game.rglob("*") if p.is_file() and (p.suffix.lower() in (".exe", ".dll", ".so", ".txt", ".ini", ".md", ".json") or p.name.endswith("-Shipping"))):
        data = clean = file.read_bytes()
        for kind in ("latin-1", "utf-16-le"):
            clean = clean.replace(who.encode(kind), instead.encode(kind))
        if clean != data:
            assert len(clean) == len(data)
            file.write_bytes(clean)
            print("whose computer it was is out of", file.relative_to(game))


def main() -> None:
    publish = "--publish" in sys.argv
    linux = "--linux" in sys.argv
    given = [each for each in sys.argv[1:] if not each.startswith("--")]
    version, iscc = given[0], given[1] if len(given) > 1 else None
    numbers = re.fullmatch(r"(\d+\.\d+\.\d+)(-beta\.\d+)?", version)
    assert numbers, "a version is like 0.2.0 or 0.2.0-beta.1"
    if publish and not iscc:
        sys.exit("without the installer nobody's game could update itself: say where ISCC.exe is")
    packaged = known_as(TOP / "unreal" / "Config" / "DefaultGame.ini")
    if packaged != version:
        sys.exit(f"the game takes itself for {packaged}: set ProjectVersion in unreal/Config/DefaultGame.ini to {version}, and package it again")
    out = TOP / "build" / "release" / (version + "-linux" if linux else version)
    game = out / "Demolition Hill"
    if out.exists():
        sys.exit(f"{out} is there already: take it away first")
    # The debug layer is Microsoft's, and nobody needs it to play.
    shutil.copytree(TOP / "build" / "package" / ("Linux" if linux else "Windows"), game, ignore=shutil.ignore_patterns("Manifest_*.txt", "*.pdb", "*.debug", "*.sym", "d3d12SDKLayers.dll"))
    nameless(game)
    read_me = READ_ME_LINUX.format(version=version) if linux else READ_ME.format(version=version).replace("\n", "\r\n")
    (game / "READ ME.txt").write_bytes(read_me.encode())
    made = [out / f"DemolitionHill-Unreal-{version}-{'Linux' if linux else 'Windows-SteamDeck-Linux'}.zip"]
    with zipfile.ZipFile(made[0], "w", zipfile.ZIP_DEFLATED, compresslevel=6) as box:
        for file in sorted(p for p in game.rglob("*") if p.is_file()):
            box.write(file, file.relative_to(out))
    if iscc and not linux:
        name = f"DemolitionHill-Unreal-{version}-Windows-Setup"
        subprocess.run([pathlib.Path(iscc).resolve(), "/Qp", f"/DVersion={version}", f"/DNumbers={numbers[1]}", f"/DFrom={game}", f"/DTo={out}", f"/DName={name}", str(TOP / "unreal" / "Scripts" / "installer.iss")], check=True)
        made.append(out / (name + ".exe"))
    sums = "".join(f"{hashlib.sha256(each.read_bytes()).hexdigest()}  {each.name}\n" for each in made)
    (out / "SHA256SUMS.txt").write_text(sums, newline="\n")
    for each in made:
        print(each.name, each.stat().st_size, "bytes")
    print(sums, end="")
    if publish:
        commit = subprocess.run(["git", "rev-parse", "HEAD"], cwd=TOP, check=True, capture_output=True, text=True).stdout.strip()
        kind = "--prerelease" if numbers[2] else "--latest"
        subprocess.run(["gh", "release", "create", TAG + version, "--repo", REPO, "--title", f"Demolition Hill Unreal {version}", "--notes", f"Demolition Hill Unreal {version}", kind, "--target", commit,
                        *map(str, made), str(out / "SHA256SUMS.txt")], check=True)


if __name__ == "__main__":
    main()
