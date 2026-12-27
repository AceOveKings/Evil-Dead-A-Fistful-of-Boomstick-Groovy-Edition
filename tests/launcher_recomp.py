"""Check RecompLauncher integration without a player profile, game or network."""
from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
PROFILE = json.loads((ROOT/'recomplauncher.json').read_bytes())
sys.path.insert(0, str(ROOT/'launcher'))
from portable import content_revision


class LauncherTests(unittest.TestCase):
    def test_setup_and_play(self):
        prep, start = PROFILE['prepare'], PROFILE['start']
        self.assertEqual(prep['program'], ['Evil Dead Launcher.exe'])
        self.assertEqual(start['program'], prep['program'])
        self.assertEqual(start['args'], ['--play'])
        self.assertEqual(start['opens'], 'game')
        self.assertEqual(prep['args'], ['--prepare', '--game={input:game}'])
        self.assertTrue(prep['keeps_copy'])
        self.assertIn('{data}/Boomstick/prepared.json', prep['done'])
        self.assertEqual(PROFILE['saves'], ['{data}/profile'])
        self.assertEqual(PROFILE['config'][0]['file'][0]['path'], '{data}/profile/EvilDead-Groovy.ini')
        self.assertEqual(PROFILE['folders']['game'][0]['path'], '{data}/Boomstick')

    def test_settings_match_game(self):
        host = (ROOT/'src/debug_menu.cpp').read_text(encoding='utf8')
        launcher = (ROOT/'launcher/Settings.cs').read_text(encoding='utf8')
        keys = set()
        for row in PROFILE['settings']:
            (key, default), = row['defaults'].items()
            section, name = key.split('/')
            self.assertEqual(section, 'Groovy')
            self.assertNotIn(key, keys)
            keys.add(key)
            self.assertIn('"'+name+'"', host)
            self.assertIn('"'+name+'"', launcher)
            if 'slider' in row:
                self.assertEqual(row['slider']['key'], key)
                self.assertTrue(row['slider']['min'] <= int(default) <= row['slider']['max'])
            else:
                self.assertIn(default, [c['set'][key] for c in row['choices']])

    def test_content_revision(self):
        with tempfile.TemporaryDirectory() as tmp:
            def revision(doc, tool):
                source = Path(tmp)/'Source.zip'
                with zipfile.ZipFile(source, 'w') as z:
                    z.writestr('kit/README.md', doc)
                    z.writestr('kit/tools/release/media.py', tool)
                return content_revision(source)
            self.assertEqual(revision('a','b'), revision('c','b'))
            self.assertEqual(revision('a','line 1\r\nline 2'), revision('a','line 1\nline 2'))
            self.assertNotEqual(revision('a','b'), revision('a','c'))

    @unittest.skipUnless(os.getenv('BOOMSTICK_TEST_KIT'), 'Set BOOMSTICK_TEST_KIT to an unpacked Windows kit')
    def test_shipped_program(self):
        root = Path(os.environ['BOOMSTICK_TEST_KIT']).resolve()
        self.assertEqual((root/'recomplauncher.json').read_bytes(), (ROOT/'recomplauncher.json').read_bytes())
        with tempfile.TemporaryDirectory(prefix='Boomstick test ') as tmp:
            storage = Path(tmp)/'recompdata'
            wrong = Path(tmp)/'wrong game'
            wrong.mkdir()
            (wrong/'Default.xbe').write_bytes(b'not a supported game')
            env = dict(os.environ, RECOMPLAUNCHER='1', RECOMPLAUNCHER_DATA=str(storage))
            for key, message in [('start','Easy Setup'), ('prepare','wrong-input game')]:
                cmd = PROFILE[key]
                args = [a.replace('{input:game}', str(wrong)) for a in cmd['args']]
                p = subprocess.run([root/cmd['program'][0], *args], cwd=root, env=env,
                                   capture_output=True, encoding='utf8', timeout=30)
                self.assertNotEqual(p.returncode, 0)
                self.assertIn(message, p.stdout)
            self.assertNotIn('progress 1 ', p.stdout)
            self.assertFalse((storage/'Boomstick/prepared.json').exists())


if __name__ == '__main__':
    unittest.main()
