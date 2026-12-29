"""Windows first-run setup. All generated files stay in this extracted package."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "launcher"))
from disc import matches_xbe

GAME = ROOT / "game"
MANIFEST = json.loads((ROOT / "recomp/disc.json").read_bytes())
EXE = "evil_dead_recomp.exe"


def pick():
    try:
        import tkinter as tk
        from tkinter.filedialog import askdirectory
        window = tk.Tk()
        window.withdraw()
        try:
            result = askdirectory(parent=window, title="Select your extracted Xbox disc folder containing Default.xbe",
                                  mustexist=True)
        finally:
            window.destroy()
    except ImportError:
        result = input("Path to the folder containing Default.xbe: ").strip().strip('"')
    if not result:
        raise SystemExit("No game folder selected.")
    return Path(result)


def verify_disc(source):
    def check(name):
        path = source / name
        if not path.is_file():
            raise ValueError(f"Missing {name}. Select the extracted disc folder that contains Default.xbe.")
        with path.open("rb") as f:
            actual = hashlib.file_digest(f, "sha256").hexdigest()
        if name == "Default.xbe":
            if not matches_xbe(actual, MANIFEST[name]):
                raise ValueError("Unsupported Default.xbe. Select the U.S. Xbox release (USA, Europe).")
        elif actual != MANIFEST[name]:
            raise ValueError(f"Unsupported or modified disc file: {name}. Check README.md for the supported version.")
    check("Default.xbe")
    for name in MANIFEST:
        if name != "Default.xbe":
            check(name)


def install_disc(source):
    # Never put custom data into the player's source, or edit a developer junction.
    if GAME.is_symlink() or GAME.is_junction():
        raise ValueError("Setup needs a separate release folder. The game directory is a link.")
    if GAME.exists():
        if source and source.resolve() != GAME.resolve():
            raise ValueError("This folder already contains game data. Run without a path to verify it, or use a fresh extraction.")
        verify_disc(GAME)
        return
    source = (source or pick()).resolve(strict=True)
    if source.is_file() and source.name.lower() == "default.xbe":
        source = source.parent
    print(f"Verifying {len(MANIFEST)} disc files ...", flush=True)
    verify_disc(source)
    with tempfile.TemporaryDirectory(dir=ROOT) as tmp:
        stage = Path(tmp) / "game"
        for name in MANIFEST:
            dest = stage / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / name, dest)
        stage.rename(GAME)


def run(tool, *args):
    if tool in ("build_jason_arcade.py", "build_crystal_lake.py"):
        print("Preparing bonus content", flush=True)
    else:
        print(f"Running {tool} ...", flush=True)
    subprocess.run([sys.executable, "-B", "-u", ROOT / "tools" / tool, *args], cwd=ROOT, check=True)


def prepare(run=run):
    for folder in ("lighting", "museum", "crystal-lake", "costumes/equip"):
        (ROOT / "media" / folder).mkdir(parents=True, exist_ok=True)
    ash = "game/ANM/ASH.XBD"
    outfit = "game/ANM/AKT.XBD"
    run("build_ash_model.py", ash, "game/ANM/AHD.XBD")
    run("build_jason_arcade.py")
    run("build_crystal_lake.py")
    run("build_stage_lights.py")
    run("build_ash_costume.py", ash, "media/costumes/medieval-ash.dds", outfit)
    run("build_costume_preview.py", outfit, "game/gfx/Guns.xmf", "media/costumes/ash-preview.bin")
    run("bake_wardrobe_detail.py")
    run("build_museum_gallery.py")
    run("release/media.py")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("disc", type=Path, nargs="?", help="Path to the extracted Xbox game files")
    parser.add_argument("--source", action="store_true", help="Build from source even with a supplied executable")
    parser.add_argument("--verify-disc", action="store_true", help="Check the supplied folder without installing")
    args = parser.parse_args()
    if args.verify_disc:
        verify_disc(args.disc or GAME)
        print("Disc verification passed.")
        return
    build = args.source or not (ROOT / EXE).is_file()
    compile_cmd = ROOT / "tools/release/compile.cmd"
    if build:
        import imageio_ffmpeg
        subprocess.run([compile_cmd, "--check"], cwd=ROOT, check=True)
    install_disc(args.disc)
    marker = ROOT / ".setup-incomplete"
    marker.touch()
    if build:
        run("release/guest.py")
    prepare()
    if build:
        subprocess.run([compile_cmd, sys.executable, imageio_ffmpeg.get_ffmpeg_exe()], cwd=ROOT, check=True)
    target = ROOT / "build" / EXE if build else ROOT / EXE
    if not target.is_file():
        raise ValueError(f"Missing game executable: {target}")
    marker.unlink()
    print(f"\nReady. Launch {target}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"Setup could not finish: {error}")
