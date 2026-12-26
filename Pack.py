"""Makes the zip players install: python Pack.py <the starter's d3d9.dll>. Run Build.ps1 first."""
import hashlib
import json
import re
import sys
import zipfile
from pathlib import Path

root = Path(__file__).parent
version = re.search(r"VERSION (\d+\.\d+\.\d+) LANG", (root / "CMakeLists.txt").read_text()).group(1)
out = root / "build" / "release" / f"reLinkRemake-v{version}.zip"
out.parent.mkdir(parents=True, exist_ok=True)
files = {"End/Binaries/Win64/d3d9.dll": Path(sys.argv[1]), "End/Mods/reLink/reLink.mod.dll": root / "build" / "reLink.mod.dll",
         "End/Mods/reLink/LICENSE.txt": root / "LICENSE", "End/Mods/reLink/AUTHOR-GUIDE.md": root / "docs" / "AUTHOR-GUIDE.md"}
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for name, path in files.items():
        z.write(path, name)
    # Without this file Vortex puts everything into End\\Content\\Paks\\~mods. "dinput" is its name for the game folder.
    steps = [{"type": "copy", "source": n.replace("/", "\\"), "destination": n.replace("/", "\\")} for n in files]
    z.writestr("vortex_override_instructions.json", json.dumps(steps + [{"type": "setmodtype", "value": "dinput"}], indent=2) + "\n")
print(out, hashlib.sha256(out.read_bytes()).hexdigest())
