"""Small synthetic XDVDFS and folder fixtures. No game files needed."""
import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'launcher'))
from disc import DiscError, MAGIC, SECTOR, import_game
from offline import TOOLS, bonus_file, check_movies, movie_paths


def entry(name, sector, size, directory=False):
    record = struct.pack('<HHIIBB', 0,0,sector,size,16 if directory else 0,len(name)) + name
    return record + bytes((-len(record))%4)


class DiscTests(unittest.TestCase):
    def setUp(self):
        root = tempfile.TemporaryDirectory()
        self.addCleanup(root.cleanup)
        self.root = Path(root.name)
        self.iso = self.root/'test.xiso.iso'
        self.expected = {'Default.xbe':b'code','Maps/t.bin':b'map'}
        self.hashes = {p:hashlib.sha256(b).hexdigest() for p,b in self.expected.items()}

    def image(self, base=0, extra=b''):
        with self.iso.open('wb') as f:
            f.seek(base+32*SECTOR)
            f.write(MAGIC+struct.pack('<II',33,2*SECTOR))
            f.seek(base+33*SECTOR)
            f.write(entry(b'DEFAULT.XBE',36,4)+extra)
            f.seek(base+34*SECTOR)
            f.write(entry(b'MAPS',35,SECTOR,True))
            f.seek(base+35*SECTOR)
            f.write(entry(b't.bin',37,3))
            f.seek(base+36*SECTOR)
            f.write(b'code')
            f.seek(base+37*SECTOR)
            f.write(b'map')

    def read(self, source):
        dest=self.root/'out'
        import_game(source,dest,self.hashes,lambda *args:None,lambda:None)
        self.assertEqual({p.relative_to(dest).as_posix():p.read_bytes()
                          for p in dest.rglob('*') if p.is_file()},self.expected)

    def test_bonus_content_labels(self):
        for step, tool in [(39, 'build_jason_arcade.py'), (43, 'build_crystal_lake.py')]:
            self.assertEqual(TOOLS[tool], (step, 'Preparing bonus content'))
        for name in ('CrystalLakeOpening.wmv', 'crystal-lake/opening-ashley.wmv'):
            with self.assertRaisesRegex(DiscError, '^Bonus movie conversion failed'):
                check_movies(self.root, {Path(name)})
        self.assertTrue(bonus_file(Path('game/Maps/ARCBIN/CrystalLake.scene')))
        self.assertTrue(bonus_file(Path('game/ANM/Male/Jason.XBD')))
        self.assertFalse(bonus_file(Path('30FPS16x9/intro.wmv')))

    def test_movies(self):
        disc = Path(__file__).resolve().parents[1]/'recomp/disc.json'
        expected = movie_paths(json.loads(disc.read_bytes()))
        self.assertEqual(len(expected), 26 + 15)
        for relative in expected:
            path = self.root/relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'video')
        check_movies(self.root, expected)
        for name in ('crystal-lake/opening-ashley-ash.wmv', '30FPS16x9/mid.wmv', '25FPS4x3/outro.wmv', '25FPS16x9/THQ.wmv',
                     '30FPS4x3/VIS.wmv', '25FPS16x9/attract.wmv', '30FPS4x3/making.wmv'):
            path = self.root/name
            path.unlink()
            (self.root/'unrelated.wmv').write_bytes(b'video')
            with self.assertRaises(DiscError):
                check_movies(self.root, expected)
            path.touch()
            with self.assertRaises(DiscError):
                check_movies(self.root, expected)
            path.write_bytes(b'video')

    def test_iso(self):
        self.image(extra=entry(b'../untrusted',36,4))
        self.read(self.iso)
        self.assertFalse((self.root/'untrusted').exists())

    def test_video_partition(self):
        self.image(0x30600)
        self.read(self.iso)

    def test_file_selection(self):
        for key,value in self.expected.items():
            p=self.root/key
            p.parent.mkdir(exist_ok=True)
            p.write_bytes(value)
        self.read(self.root/'Default.xbe')

    def test_truncated(self):
        self.image()
        with self.iso.open('r+b') as f:
            f.truncate(37*SECTOR)
        with self.assertRaises(DiscError):self.read(self.iso)

    def test_duplicate(self):
        self.image(extra=entry(b'Default.xbe',36,4))
        with self.assertRaises(DiscError):self.read(self.iso)

    def test_modified_game(self):
        self.image()
        self.hashes['Default.xbe']='0'*64
        with self.assertRaises(DiscError):self.read(self.iso)

    def test_missing_data(self):
        (self.root/'Default.xbe').write_bytes(b'code')
        with self.assertRaises(DiscError):self.read(self.root)


if __name__=='__main__':
    unittest.main()
