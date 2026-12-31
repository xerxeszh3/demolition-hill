#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The game as a folder that runs without Unreal, on Linux:
#   package.sh /path/to/UE_5.9 [/path/to/put/it]
# It ends up in build/package/Linux unless told otherwise. Unreal can't build
# for Windows from here: that's package.bat, on a Windows PC.
set -euo pipefail

UNREAL=${1:?usage: package.sh /path/to/UE_5.9 [/path/to/put/it]}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${2:-$ROOT/build/package}

(cd "$ROOT/unreal/Link" && cargo build --release --locked --target-dir "$ROOT/build/link")

# The art in the project is made out of Art and game/assets. Without this, what's
# packed is whatever was made the last time.
"$UNREAL/Engine/Build/BatchFiles/Linux/Build.sh" DemolitionHillEditor Linux Development -project="$ROOT/unreal/DemolitionHill.uproject"
"$UNREAL/Engine/Binaries/Linux/UnrealEditor-Cmd" "$ROOT/unreal/DemolitionHill.uproject" -run=pythonscript \
    -script="$ROOT/unreal/Scripts/import_art.py" -unattended -nosplash -AllowCommandletRendering -RenderOffscreen

"$UNREAL/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun -project="$ROOT/unreal/DemolitionHill.uproject" \
    -platform=Linux -target=DemolitionHill -clientconfig=Shipping -build -cook -stage -pak -iostore -compressed \
    -nodebuginfo -unattended -nop4 -utf8output -stagingdirectory="$OUT"

cp "$ROOT/LICENSE" "$OUT/Linux/LICENSE.txt"
cp "$ROOT/ASSETS.md" "$OUT/Linux/ASSETS.md"
python3 "$ROOT/unreal/Link/licences.py" "$OUT/Linux/LICENCES-link.txt"
echo "Done: $OUT/Linux/DemolitionHill.sh"
