"""Read only the Xbox files requested by the game's known-good manifest.

XDVDFS sector layout follows xboxrecomp/tools/xiso/xdvdfs.py (MIT).
Directory entries supply byte ranges only. All output paths come from our manifest.
"""
import hashlib
import os
from pathlib import Path
import struct

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
BASES = (0, 0x18300000, 0xFD90000, 0x30600, 0xFD90)
BLOCK = 1024 * 1024

# Both are U.S. TQ01103L, version 3. RC7's disc.json fingerprints the
# original project XISO. The retail DVD has a one-byte difference in .text.
# Keep this exception tied to that exact manifest, including for RC7 kits.
US_XISO_XBE = "b55bfe4b13db7d90264b92761248e461e2496ea0cf5c2b7f7bc717295365f889"
US_RETAIL_XBE = "500ac34f3ec446f4fa0046beb522862b553a1e84148baed8771d016f9c67ac71"


def matches_xbe(actual, expected):
    return actual == expected or (expected == US_XISO_XBE and actual == US_RETAIL_XBE)


class DiscError(Exception):
    pass


class Image:
    def __init__(self, stream, manifest):
        self.f = stream
        self.size = os.fstat(stream.fileno()).st_size
        self.entries = {}
        self.seen = set()
        self.allowed = {p.lower() for p in manifest}
        self.dirs = {p[:i] for p in self.allowed for i, c in enumerate(p) if c == '/'}
        for base in BASES:
            self.f.seek(base + 32 * SECTOR)
            header = self.f.read(SECTOR)
            if len(header) == SECTOR and header.startswith(MAGIC):
                self.base = base
                self.directory("", *struct.unpack_from("<II", header, 20))
                return
        raise DiscError("Choose an original Xbox ISO or XISO, or use the extracted game folder.")

    def span(self, sector, length):
        start = self.base + sector * SECTOR
        if start + length > self.size:
            raise DiscError("This Xbox image is incomplete. Try another copy of your disc.")
        return start

    def directory(self, parent, sector, length):
        if not length or length > 8 * 1024 * 1024 or sector in self.seen:
            raise DiscError("The Xbox disc directory is damaged.")
        self.seen.add(sector)
        self.f.seek(self.span(sector, length))
        data = self.f.read(length)
        if len(data) != length:
            raise DiscError("Could not read the full Xbox disc directory.")
        for offset in range(0, length, SECTOR):
            page = data[offset:offset + SECTOR]
            pos = 0
            while pos + 14 <= len(page):
                left, right, start, n, flags, size = struct.unpack_from("<HHIIBB", page, pos)
                if left == right == 0xffff or not size:
                    break
                raw = page[pos+14:pos+14+size]
                pos += (14 + size + 3) & ~3
                if len(raw) != size:
                    raise DiscError("A file name is truncated in this Xbox image.")
                if not raw.isascii() or b"/" in raw or b"\\" in raw:
                    continue
                key = parent + raw.decode("ascii").lower()
                if flags & 16:
                    if key in self.dirs:
                        self.directory(key + "/", start, n)
                elif key in self.allowed:
                    if key in self.entries:
                        raise DiscError("The disc lists a required file more than once.")
                    self.entries[key] = self.span(start, n), n


def import_game(source, target, manifest, progress, check):
    """Copy verified files and return the imported Default.xbe SHA-256."""
    source = Path(source)
    if source.is_file() and source.name.lower() == "default.xbe":
        source = source.parent
    if source.is_dir() and not (source / "Default.xbe").is_file() and (source / "game/Default.xbe").is_file():
        source = source / "game"
    if not source.is_dir() and (not source.is_file() or source.suffix.lower() not in (".iso", ".xiso")):
        raise DiscError("Choose an Xbox ISO, XISO, Default.xbe, or an extracted game folder.")
    # Keep all reads on one handle, including validation and the copy.
    iso = source.open("rb") if source.is_file() else None
    try:
        entries = Image(iso, manifest).entries if iso else {}
        def locate(key):
            if iso:
                return entries.get(key.lower())
            path = source / key
            return (path, path.stat().st_size) if path.is_file() else None

        def stream(name, info, update):
            start, size = info
            dst = target / name
            dst.parent.mkdir(exist_ok=True, parents=True)
            h = hashlib.sha256()
            src = iso or start.open("rb")
            try:
                if iso:
                    src.seek(start)
                with dst.open('xb') as out:
                    remaining = size
                    while remaining:
                        check()
                        b = src.read(min(BLOCK, remaining))
                        if not b:
                            raise DiscError("Incomplete disc file: " + name)
                        h.update(b)
                        out.write(b)
                        remaining -= len(b)
                        update(len(b))
                actual = h.hexdigest()
                if name == "Default.xbe":
                    if not matches_xbe(actual, manifest[name]):
                        raise DiscError("Unsupported Default.xbe. Select the original U.S. Xbox release of A Fistful of Boomstick (USA, Europe).")
                elif actual != manifest[name]:
                    raise DiscError("Modified or incomplete disc file: " + name)
                return actual
            finally:
                if not iso:
                    src.close()

        boot = locate("Default.xbe")
        if boot is None:
            raise DiscError("Default.xbe is missing. Select the original Xbox disc or its extracted folder.")
        if boot[1] > 32 * 1024 * 1024:
            raise DiscError("This is not a supported copy of A Fistful of Boomstick.")
        xbe_digest = stream("Default.xbe", boot, lambda _: None)
        files = []
        for name in manifest:
            if name == "Default.xbe":
                continue
            item = locate(name)
            if item is None:
                raise DiscError("Incomplete game. Missing " + name)
            files.append((name, item))
        total = sum(item[1] for _, item in files)
        if total > 4 * 1024**3:
            raise DiscError("Unexpected disc size. Check the game and region.")
        if iso:
            files.sort(key=lambda pair: pair[1][0])
        done = 0
        def advance(count):
            nonlocal done
            done += count
            progress(4 + done * 27 // max(1, total), "Copying and checking Xbox files")
        for name, item in files:
            check()
            stream(name, item, advance)
        return xbe_digest
    finally:
        if iso:
            iso.close()
