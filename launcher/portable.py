"""Build-time packaging for the local Windows launcher. No player-side installer."""
from pathlib import Path
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
NAME = "Evil Dead Launcher"
EXE = "evil_dead_recomp.exe"


def sha(p):
    with p.open("rb") as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def runtime(folder, wheels):
    if sys.platform != 'win32' or sys.version_info[:2] != (3,13) or sys.maxsize < 2**32:
        raise RuntimeError("Build the player package with x64 CPython 3.13 on Windows")
    py = Path(sys.base_prefix)
    folder.mkdir(parents=True)
    for name in ('python.exe', 'python313.dll', 'python3.dll', 'vcruntime140.dll',
                 'vcruntime140_1.dll', 'LICENSE.txt'):
        shutil.copyfile(py/name, folder/name)
    for p in (py/'DLLs').iterdir():
        if p.suffix in ('.dll', '.pyd') and not p.name.lower().startswith(
                ('tk', 'tcl', '_tkinter', '_test', 'winsound', '_sqlite', 'sqlite', '_ctypes_test')):
            shutil.copyfile(p, folder/p.name)
    omit = {'site-packages', 'test', 'tests', 'idlelib', 'turtledemo', 'tkinter',
            'ensurepip', 'venv', 'lib2to3', 'unittest-data', '__pycache__'}
    with zipfile.ZipFile(folder/'python313.zip','w',zipfile.ZIP_DEFLATED) as lib:
        for path in sorted((py/'Lib').rglob('*.py')):
            name = path.relative_to(py/'Lib')
            if not omit.intersection(name.parts):
                lib.write(path, name.as_posix())
    (folder/'python313._pth').write_text('python313.zip\n.\npackages\n',encoding='ascii')
    for name in ('disc.py', 'offline.py', 'updates.py'):
        shutil.copyfile(HERE/name, folder/name)
    for line in (HERE/'wheels.sha256').read_text().splitlines():
        digest, name = line.split()
        wheel = wheels/name
        if not wheel.is_file() or sha(wheel)!=digest:
            raise RuntimeError("Missing or mismatched wheel: "+name)
        with zipfile.ZipFile(wheel) as z:
            for path in z.namelist():
                if '/tests/' not in path and '/test/' not in path and '/include/' not in path:
                    z.extract(path, folder/'packages')
    shutil.copyfile(HERE/'GPL-3.0.txt', folder/'FFmpeg-GPL-3.0.txt')
    ffmpeg = next((folder/'packages/imageio_ffmpeg/binaries').glob('*.exe'))
    with (folder/'FFmpeg-build.txt').open('wb') as out:
        for option in ('-version', '-L'):
            subprocess.run([ffmpeg, '-hide_banner', option], stdout=out, stderr=subprocess.STDOUT, check=True)
    subprocess.run([folder/'python.exe', '-I','-B','-c',
                    'import sys, numpy, PIL.Image, PIL.ImageFont, imageio_ffmpeg, moderngl, glcontext; '
                    'assert sys.flags.isolated and "pip" not in sys.modules'], check=True)


def content_revision(source):
    """Rebuild imported content only when its inputs or conversion code change."""
    h=hashlib.sha256()
    for script in ('disc.py', 'offline.py'):
        h.update((HERE/script).read_bytes().replace(b'\r\n',b'\n'))
    with zipfile.ZipFile(source) as archive:
        for name in sorted(archive.namelist()):
            relative=name.split('/',1)[1]
            if relative.startswith(('assets/', 'media/', 'tools/', 'recomp/disc.json', 'src/crystal_lake_shaders.h')):
                if relative.startswith('tools/release/') and relative not in (
                        'tools/release/media.py','tools/release/setup_game.py','tools/release/requirements.txt'):
                    continue
                h.update(relative.encode('utf-8')+b'\0')
                data=archive.read(name)
                # A Windows checkout can change line endings without changing
                # imported content. Never normalize binary disc or art assets.
                if relative.endswith(('.py','.json','.h','.txt')):
                    data=data.replace(b'\r\n',b'\n')
                h.update(hashlib.sha256(data).digest())
    return h.hexdigest()


def data(dest, source, executable, wheels):
    folder = dest/'Data'
    (folder/'bin').mkdir(parents=True)
    shutil.copyfile(executable, folder/'bin'/EXE)
    shutil.copyfile(executable.with_name('boomstick_pad.dll'),folder/'bin'/'boomstick_pad.dll')
    shutil.copyfile(source, folder/'Source.zip')
    runtime(folder/'Runtime', wheels)
    # Use the same isolated NumPy installation as the player setup tools.
    subprocess.run([folder/'Runtime/python.exe','-I','-B',HERE/'score.py',
                    folder/'AfterMidnight.adp'],check=True)
    (folder/'Runtime/payload.json').write_text(json.dumps(
        {'source':sha(source), 'game':sha(executable), 'content':content_revision(source)},
        indent=2)+'\n', encoding='ascii')


def build(dest, pad=None):
    compiler = Path(os.environ['SystemRoot'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    output = dest/(NAME+'.exe')
    args = [compiler, '/nologo', '/target:winexe', '/optimize+', '/platform:x64',
            '/win32manifest:'+str(HERE/'app.manifest'), '/out:'+str(output), '/codepage:65001',
            '/reference:System.Drawing.dll', '/reference:System.Windows.Forms.dll', '/reference:System.Core.dll',
            '/reference:System.IO.Compression.dll']
    resources = ['/resource:'+str(path)+','+path.name for path in sorted((HERE/'art').glob('*.png'))]
    with tempfile.TemporaryDirectory() as temp:
        helper = Path(temp)/'make-icon.exe'
        subprocess.run([compiler,'/nologo','/target:exe','/out:'+str(helper),
                        '/reference:System.Drawing.dll',HERE/'Icon.cs'], check=True)
        icon = Path(temp)/'launcher.ico'
        subprocess.run([helper,icon],check=True)
        sources = sorted(p for p in HERE.glob('*.cs') if p.name!='Icon.cs')
        if pad is not None:
            native = Path(temp)/'Data/bin'
            native.mkdir(parents=True)
            shutil.copyfile(pad,native/pad.name)
        tests = Path(temp)/'launcher-tests.exe'
        subprocess.run([compiler, '/nologo', '/target:exe', '/main:LauncherTests', '/platform:x64',
                        '/codepage:65001', '/reference:System.IO.Compression.dll', '/out:'+str(tests), *resources, *sources,
                        ROOT/'tests/launcher_options.cs'], check=True)
        subprocess.run([tests], check=True, timeout=60)
        subprocess.run([*args, '/win32icon:'+str(icon), *resources, *sources],check=True)
    return output


def export(dest, source, executable, wheels):
    if not executable.is_file() or executable.name != EXE:
        raise ValueError('Supply the verified Release executable')
    blob = executable.read_bytes()
    if not blob.startswith(b'MZ') or any("UnlockAllCostumes".encode(c) in blob for c in ('ascii','utf-16le')):
        raise ValueError('Expected the earned-costumes release build')
    with tempfile.TemporaryDirectory(dir=dest) as temp:
        tmp = Path(temp)
        target = tmp/NAME
        target.mkdir()
        if wheels is None:
            wheels = tmp/'wheels'
            packages = [line.split()[1].split('-') for line in (HERE/'wheels.sha256').read_text().splitlines()]
            subprocess.run([sys.executable,'-m','pip','download','--disable-pip-version-check',
                            '--only-binary=:all:','--no-deps','-d',wheels,
                            *(f'{n}=={v}' for n,v,*_ in packages)],check=True)
        build(target,executable.with_name('boomstick_pad.dll'))
        data(target,source,executable,wheels)
        shutil.copyfile(HERE/'PLAY.txt',target/'PLAY.txt')
        shutil.copyfile(ROOT/'recomplauncher.json',target/'recomplauncher.json')
        shutil.copyfile(ROOT/'THIRD_PARTY.md',target/'Data'/'Credits.md')
        archive = dest/'EvilDead-Boomstick-Windows-x64.zip'
        checksum = archive.with_suffix('.zip.sha256')
        if archive.exists() or checksum.exists():
            raise FileExistsError('Choose an empty release folder')
        with zipfile.ZipFile(tmp/archive.name, 'w', zipfile.ZIP_DEFLATED, compresslevel=5) as z:
            for p in sorted(target.rglob('*')):
                if p.is_file():
                    z.write(p,p.relative_to(tmp).as_posix(),compress_type=zipfile.ZIP_STORED if p.suffix=='.zip' else None)
        with zipfile.ZipFile(tmp/archive.name) as z:
            if z.testzip():
                raise RuntimeError("Windows ZIP failed validation")
        (tmp/archive.name).rename(archive)
        checksum.write_text(f"{sha(archive)}  {archive.name}\n", encoding="ascii")
        print(archive.name, archive.stat().st_size, "bytes")
