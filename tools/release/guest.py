"""Preserve title-specific edits without bundling translated game code."""
import argparse
import difflib
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "launcher"))
from disc import US_RETAIL_XBE, matches_xbe

META = ROOT / "recomp"
GEN = ROOT / "src/recomp/gen"
XBE = ROOT / "game/Default.xbe"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def sources(folder):
    return {p.name: p.read_bytes().replace(b"\r\n", b"\n")
            for p in sorted(folder.iterdir()) if p.suffix in {".c", ".h"}}


def translation_manifest(xbe_hash):
    if not matches_xbe(xbe_hash, (META / "xbe.sha256").read_text().strip()):
        raise ValueError("Unsupported Default.xbe. See README.md for the supported disc.")
    manifest = json.loads((META / "translated.json").read_bytes())
    # The retail disc changes just one unedited translation unit. Validate the
    # output for the actual input without rewriting the player's executable.
    if xbe_hash == US_RETAIL_XBE:
        for entry in manifest.values():
            if "retail" in entry:
                entry["base"] = entry["result"] = entry["retail"]
    return manifest


def translate(runtime, target):
    cmd = [sys.executable, "-B", "-m", "tools.recomp", str(XBE), "--all",
           "--game-name", "Evil Dead: A Fistful Of Boomstick", "--split", "250",
           "--disasm-dir", str(META), "--abi-dir", str(META), "--func-id-dir", str(META),
           "--gen-dir", str(target), "-o", str(target / "report")]
    subprocess.run(cmd, cwd=runtime, check=True, env={**os.environ, "PYTHONHASHSEED": "0"})


def record(raw, current):
    """Store deleted line counts and just the replacement text. Coordinates are 1-based."""
    if raw.keys() != current.keys():
        raise ValueError("Expected the same generated files in both directories")
    manifest = {}
    previous = json.loads((META / "translated.json").read_bytes())
    for name, entry in previous.items():
        if "retail" in entry and (raw[name] != current[name] or
                                  digest(raw[name]) not in (entry["base"], entry["retail"])):
            raise ValueError(f"Recheck both U.S. translations before recording changes to {name}.")
    for name, data in raw.items():
        path = META / (name + ".edits")
        manifest[name] = {"base": digest(data), "result": digest(current[name])}
        if "retail" in previous.get(name, {}):
            manifest[name] = previous[name]
        if data == current[name]:
            if path.exists():
                path.unlink()
            continue
        a, b = data.splitlines(keepends=True), current[name].splitlines(keepends=True)
        with path.open("wb") as out:
            for tag, i, j, k, l in difflib.SequenceMatcher(None, a, b).get_opcodes():
                if tag != "equal":
                    out.write(f"@@ {i+1} -{j-i} +{l-k} @@\n".encode())
                    out.writelines(b[k:l])
    (META / "translated.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="ascii")


def apply_edits(data, path):
    lines = data.splitlines(keepends=True)
    result = []
    cursor = 0
    edits = iter(path.read_bytes().replace(b"\r\n", b"\n").splitlines(keepends=True))
    for header in edits:
        begin, start, remove, add, end = header.split()
        index = int(start) - 1
        if begin != b"@@" or end != b"@@" or not cursor <= index <= len(lines):
            raise ValueError(f"Invalid edit in {path.name} at {header!r}")
        result.extend(lines[cursor:index])
        cursor = index - int(remove)
        for _ in range(int(add)):
            result.append(next(edits))
    return b"".join(result + lines[cursor:])


def verify(files, manifest, field):
    if files.keys() != manifest.keys():
        raise ValueError(f"Unexpected generated file set: {files.keys() ^ manifest.keys()}")
    for name, data in files.items():
        if digest(data) != manifest[name][field]:
            raise ValueError(f"{name} differs from the expected {field}. Check disc, tools and local edits.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", type=Path, default=ROOT / "third_party/xboxrecomp")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--record", action="store_true", help="Maintainers only. Update edits from current gen/.")
    mode.add_argument("--check", action="store_true", help="Compare the local sources to the recorded result.")
    args = parser.parse_args()
    if args.check and not XBE.exists():
        xbe_hash = (META / "xbe.sha256").read_text().strip()
    else:
        xbe_hash = digest(XBE.read_bytes())
    manifest = translation_manifest(xbe_hash)
    if args.check:
        verify(sources(GEN), manifest, "result")
        return
    with tempfile.TemporaryDirectory() as tmp:
        target = Path(tmp)
        translate(args.runtime.resolve(), target)
        raw = sources(target)
    if args.record:
        record(raw, sources(GEN))
        manifest = translation_manifest(xbe_hash)
    verify(raw, manifest, "base")
    for name, entry in manifest.items():
        if entry["base"] != entry["result"]:
            raw[name] = apply_edits(raw[name], META / (name + ".edits"))
    verify(raw, manifest, "result")
    # Never replace developer edits. A partial, matching tree is safe to finish.
    GEN.mkdir(parents=True, exist_ok=True)
    existing = sources(GEN)
    for name, data in existing.items():
        if raw.get(name) != data:
            raise ValueError(f"Back up local edits in {GEN} before generating ({name})")
    for name, data in raw.items():
        if name not in existing:
            (GEN / name).write_bytes(data)
    print(f"Verified {len(raw)} translated files including all title patches.")


if __name__ == "__main__":
    main()
