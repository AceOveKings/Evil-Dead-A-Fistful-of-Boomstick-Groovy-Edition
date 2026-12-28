"""Offline fixtures for the standalone updater. Never contact or publish to GitHub."""
import hashlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'launcher'))
import updates as u


def release(tag, data=b'download', **flags):
    asset = dict(state='uploaded',name=u.ASSET,size=len(data),
                 digest='sha256:'+hashlib.sha256(data).hexdigest())
    return dict(tag_name=tag,assets=[dict(asset,name='Source.zip'),asset],**flags)


def package(content='base'):
    files = {name:b'new launcher' for name in u.PACKAGE[:3]}
    for name in ('bin/'+u.EXE,'bin/boomstick_pad.dll','Source.zip',
                 'Runtime/python.exe','Runtime/offline.py','Runtime/updates.py'):
        files['Data/'+name] = b'new file'
    files['Data/Runtime/payload.json'] = json.dumps(
        dict(content=content,game=hashlib.sha256(b'new file').hexdigest())).encode()
    buf = io.BytesIO()
    with zipfile.ZipFile(buf,'w') as z:
        for name,data in files.items():
            z.writestr(u.APP+'/'+name,data)
    return buf.getvalue()


class Updates(unittest.TestCase):
    def setUp(self):
        temp=tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        env=patch.dict(os.environ)
        env.start()
        self.addCleanup(env.stop)
        os.environ.pop('RECOMPLAUNCHER_DATA',None)
        self.root=root=Path(temp.name)/'My Launcher'
        (root/'Data/Runtime').mkdir(parents=True)
        (root/'Data/Runtime/payload.json').write_text('{"content":"base"}')
        (root/'Data/Setup.log').write_text('setup')
        (root/u.LAUNCHER).write_bytes(b'old launcher')
        (root/'Boomstick/game').mkdir(parents=True)
        (root/'Boomstick/game/Default.xbe').write_bytes(b'my game')
        (root/'Boomstick'/u.EXE).write_bytes(b'old game')
        (root/'Boomstick'/u.INDEX).write_text('Boomstick offline v1\n'+u.EXE+'\t8\told\ngame/Default.xbe\t7\tdisc\n')
        (root/'Boomstick/xbox_kernel.log').write_text('game')
        (root/'recompdata/profile').mkdir(parents=True)
        (root/'recompdata/profile/save').write_text('progress')

    def staged(self, content='base', check=lambda:None):
        data=package(content)
        with patch.object(u,'request',return_value=io.BytesIO(data)), patch.object(u,'progress'):
            folder=u.stage(self.root,'v1.0.0-rc6',release('',data)['assets'][1],check)
        return self.root/folder

    def test_versions(self):
        rs = [release('v1.0.0-rc10',prerelease=True),release('v1.0.0-rc6'),
              release('v2.0.0',draft=True),release('v3.0.0/../bad'),release('unrelated')]
        tag,asset = u.latest(rs,'v1.0.0-rc5')
        self.assertEqual((tag,asset['name']),('v1.0.0-rc10',u.ASSET))
        self.assertIsNone(u.latest(rs,'v1.0.0'))
        self.assertEqual(u.latest(rs+[release('v1.0.0')],'v1.0.0-rc10')[0],'v1.0.0')
        self.assertIsNone(u.latest([release('v1.0.1-rc1')],'v1.0.0'))

    def test_check_only_announces_available_windows_builds(self):
        releases=[release('v1.0.0-rc6'),release('v1.0.0-rc8',draft=True),release('v1.0.0')]
        releases[-1]['assets'].pop()  # Only the source archive has been uploaded.
        for expected in ('CURRENT|v1.0.0-rc6','NEW|v1.0.0-rc7'):
            with patch.object(u,'request',return_value=io.BytesIO(json.dumps(releases).encode())), \
                 patch.object(u,'stage') as stage, patch('sys.stdout',new_callable=io.StringIO) as output:
                u.main(['--check','v1.0.0-rc6'])
                self.assertEqual(output.getvalue().strip(),expected)
                stage.assert_not_called()
            releases.append(release('v1.0.0-rc7',prerelease=True))

    def test_checksum_required(self):
        r=release('v1.1.0')
        r['assets'][1]['digest']=None
        with patch.object(u,'request',return_value=io.BytesIO(json.dumps([r]).encode())):
            with self.assertRaises(u.UpdateError):u.check_release('v1.0.0')
        for data in (b'tampered',b'bad',b'too many bytes'):
            with self.subTest(data=data), patch.object(u,'request',return_value=io.BytesIO(data)), patch.object(u,'progress'):
                with self.assertRaises(u.UpdateError):
                    u.stage(self.root,'v1.0.1',release('')['assets'][1],lambda:None)
                self.unchanged()

    def test_paths(self):
        for item in ('Data/../escape','Data/CON.txt','Data/a:b','Data/a\\b','Data/./a',
                     'Data/over.','Boomstick/game/Default.xbe','Data//x','Data/foo /a','PLAY.txt/folder'):
            with self.subTest(item=item),self.assertRaises(u.UpdateError):
                u.member(zipfile.ZipInfo(u.APP+'/'+item))
        link=zipfile.ZipInfo(u.APP+'/Data/link')
        link.external_attr=0o120777<<16
        with self.assertRaises(u.UpdateError):u.member(link)
        with self.assertRaises(u.UpdateError):u.member(zipfile.ZipInfo('unexpected.exe'))

    def unchanged(self):
        self.assertEqual((self.root/u.LAUNCHER).read_bytes(),b'old launcher')
        self.assertEqual((self.root/'Boomstick'/u.EXE).read_bytes(),b'old game')
        self.assertIn('\t8\told',(self.root/'Boomstick'/u.INDEX).read_text())
        self.assertEqual((self.root/'Data/Setup.log').read_text(),'setup')
        self.assertFalse(list(self.root.glob('.staging-*')))
        self.preserved()

    def preserved(self):
        self.assertEqual((self.root/'Boomstick/game/Default.xbe').read_bytes(),b'my game')
        self.assertEqual((self.root/'recompdata/profile/save').read_text(),'progress')
        self.assertEqual((self.root/'Boomstick/xbox_kernel.log').read_text(),'game')

    def test_update(self):
        work=self.staged()
        self.unchanged()
        starts=[]
        u.replace(self.root,work,starts.append)
        self.assertEqual(starts,['--updated'])
        self.assertEqual((self.root/u.LAUNCHER).read_bytes(),b'new launcher')
        self.assertEqual((work/'previous'/u.LAUNCHER).read_bytes(),b'old launcher')
        self.assertEqual((self.root/'Boomstick'/u.EXE).read_bytes(),b'new file')
        index=(self.root/'Boomstick'/u.INDEX).read_text()
        self.assertIn(hashlib.sha256(b'new file').hexdigest(),index)
        self.assertIn('game/Default.xbe\t7\tdisc',index)
        self.assertEqual((self.root/'Data/Setup.log').read_text(),'setup')
        self.preserved()

    def test_rollback(self):
        work=self.staged()
        def fail(_):raise PermissionError('in use')
        with self.assertRaises(PermissionError):u.replace(self.root,work,fail)
        self.unchanged()

    def test_incomplete_stage(self):
        work=self.staged()
        (work/'new/Data').rename(work/'new/missing')
        with self.assertRaises(OSError):u.replace(self.root,work,self.fail)
        self.unchanged()

    def test_cancel_and_managed(self):
        def stop():raise u.UpdateError('cancelled')
        with self.assertRaises(u.UpdateError):self.staged(check=stop)
        self.unchanged()
        os.environ['RECOMPLAUNCHER_DATA']=str(self.root/'recompdata')
        with self.assertRaises(u.UpdateError):self.staged()
        self.unchanged()

    def test_preparation_failure(self):
        with patch.object(u.subprocess,'Popen',side_effect=OSError('failed import')),self.assertRaises(OSError):
            self.staged('changed')
        self.unchanged()


if __name__=='__main__':
    unittest.main()
