# SPDX-License-Identifier: GPL-3.0-or-later
"""Fetches what the game needs for AMD FSR and Anti-Lag 2 into build/fsr:

    python unreal/Scripts/get_fsr.py

They're AMD's own files, at one fixed version, and each is checked against the
hash below. The game builds and runs without them; it only has no FSR then.
"""
import hashlib
import sys
import urllib.request
from pathlib import Path

VERSION = "7539ae8b6568ad29ed78a753404351daf3b5cca7"  # AMD FSR SDK 2.4.0
FROM = f"https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/{VERSION}/"
INTO = Path(__file__).resolve().parents[2] / "build" / "fsr"
FILES = {
    "Kits/FidelityFX/api/include/ffx_api.h": ("include/api/include/ffx_api.h", "4d9dcf243ef5efbf03340a02f16b51a22053243a22e8a9a0b3ce91c26982b4bf"),
    "Kits/FidelityFX/api/include/ffx_api_types.h": ("include/api/include/ffx_api_types.h", "53f07c113a9ba493f297656e4481b6539aed0afc9f3cc8da682aa477d270c46c"),
    "Kits/FidelityFX/api/include/dx12/ffx_api_dx12.h": ("include/api/include/dx12/ffx_api_dx12.h", "c9afbc3c4c673723e9e5369a666f0ff54560543b5a93537f8ff453bf1c3bf530"),
    "Kits/FidelityFX/upscalers/include/ffx_upscale.h": ("include/upscalers/include/ffx_upscale.h", "13091e7fe5fd9c82b1fb7c044b9f08f664d9653f599d2ea500738709236fca4d"),
    "Kits/OpenSource/amd/antilag2/ffx_antilag2_dx12.h": ("include/antilag2/ffx_antilag2_dx12.h", "a4bea0c4e8c3d800a3cf4f1e9690bf927aa7b9b7f02ffa2bece28d9aac60b4a6"),
    "Kits/OpenSource/amd/antilag2/LICENSE.txt": ("LICENCE-antilag2.txt", "b516b8fe7e52d5afe96045f43266c6d2fd4c10963cb624bcf1142b615d3ad4a7"),
    "docs/license.md": ("LICENCE-fsr.md", "410f9c138e766e846acf2dc93db768198def0293a017d7e3296815b451688dbe"),
    "Kits/FidelityFX/signedbin/amd_fidelityfx_loader_dx12.dll": ("bin/amd_fidelityfx_loader_dx12.dll", "e2191d3c0828be45eb8affd4e3ec0378f2293adc345b772a7170edcf3b021ecb"),
    "Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll": ("bin/amd_fidelityfx_upscaler_dx12.dll", "aad4fccccb29084a655f9a4f9f613bd22c8c03fb4a0f8840148cc6543b4ccace"),
}


def main() -> int:
    for name, (where, wanted) in FILES.items():
        to = INTO / where
        if to.exists() and hashlib.sha256(to.read_bytes()).hexdigest() == wanted:
            continue
        with urllib.request.urlopen(FROM + name, timeout=120) as answer:
            data = answer.read()
        if hashlib.sha256(data).hexdigest() != wanted:
            print(f"{name} isn't the file it should be; nothing is kept of it")
            return 1
        to.parent.mkdir(parents=True, exist_ok=True)
        to.write_bytes(data)
        print(f"{where}: {len(data):,} bytes")
    print(f"All there: {INTO}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
