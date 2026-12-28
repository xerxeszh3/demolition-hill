# SPDX-License-Identifier: GPL-3.0-or-later
"""What package.bat has made, ready to hand out: a zip for everything, and an installer for Windows.

    python unreal/Scripts/release.py 0.2.0 [C:\\path\\to\\ISCC.exe]

They end up in build/release/VERSION, with their checksums. ISCC.exe is Inno
Setup's compiler (jrsoftware.org); without it there's no installer.
"""
import hashlib
import pathlib
import re
import shutil
import subprocess
import sys
import zipfile

TOP = pathlib.Path(__file__).resolve().parents[2]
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


def nameless(game: pathlib.Path) -> None:
    """The compiler leaves the paths it worked in, and with them whose computer it was."""
    who = pathlib.Path.home().name
    instead = "builder".ljust(len(who), "_")[: len(who)]
    for file in sorted(p for p in game.rglob("*") if p.suffix.lower() in (".exe", ".dll", ".txt", ".ini", ".md", ".json")):
        data = clean = file.read_bytes()
        for kind in ("latin-1", "utf-16-le"):
            clean = clean.replace(who.encode(kind), instead.encode(kind))
        if clean != data:
            assert len(clean) == len(data)
            file.write_bytes(clean)
            print("whose computer it was is out of", file.relative_to(game))


def main() -> None:
    version = sys.argv[1]
    assert re.fullmatch(r"\d+\.\d+\.\d+", version), "a version is like 0.2.0"
    out = TOP / "build" / "release" / version
    game = out / "Demolition Hill"
    if out.exists():
        sys.exit(f"{out} is there already: take it away first")
    # The debug layer is Microsoft's, and nobody needs it to play.
    shutil.copytree(TOP / "build" / "package" / "Windows", game, ignore=shutil.ignore_patterns("Manifest_*.txt", "*.pdb", "d3d12SDKLayers.dll"))
    nameless(game)
    (game / "READ ME.txt").write_bytes(READ_ME.format(version=version).replace("\n", "\r\n").encode())
    made = [out / f"DemolitionHill-Unreal-{version}-Windows-SteamDeck-Linux.zip"]
    with zipfile.ZipFile(made[0], "w", zipfile.ZIP_DEFLATED, compresslevel=6) as box:
        for file in sorted(p for p in game.rglob("*") if p.is_file()):
            box.write(file, file.relative_to(out))
    if len(sys.argv) > 2:
        name = f"DemolitionHill-Unreal-{version}-Windows-Setup"
        subprocess.run([pathlib.Path(sys.argv[2]).resolve(), "/Qp", f"/DVersion={version}", f"/DFrom={game}", f"/DTo={out}", f"/DName={name}", str(TOP / "unreal" / "Scripts" / "installer.iss")], check=True)
        made.append(out / (name + ".exe"))
    sums = "".join(f"{hashlib.sha256(each.read_bytes()).hexdigest()}  {each.name}\n" for each in made)
    (out / "SHA256SUMS.txt").write_text(sums, newline="\n")
    for each in made:
        print(each.name, each.stat().st_size, "bytes")
    print(sums, end="")


if __name__ == "__main__":
    main()
