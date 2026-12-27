"""Opt-in GitHub updates for the standalone Windows installation."""
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
import zipfile

REPO = 'AceOveKings/Evil-Dead-A-Fistful-of-Boomstick-Groovy-Edition'
ASSET = 'EvilDead-Boomstick-Windows-x64.zip'
APP = 'Evil Dead Launcher'
LAUNCHER = APP+'.exe'
EXE = 'evil_dead_recomp.exe'
INDEX = 'installation.tsv'
PACKAGE = (LAUNCHER, 'PLAY.txt', 'recomplauncher.json', 'Data')
MAX_DOWNLOAD = 2 * 1024**3
MAX_INSTALLED = 4 * 1024**3
RUNTIME = Path(__file__).resolve().parent


class UpdateError(Exception):
    pass


def version(tag):
    match = re.fullmatch(r'v(\d{1,5})\.(\d{1,5})\.(\d{1,5})(?:-rc([1-9]\d{0,4}))?', tag)
    if match:
        major, minor, patch, rc = match.groups()
        return int(major), int(minor), int(patch), rc is None, int(rc or 0)


def latest(releases, current):
    """RC builds follow RC and stable. A stable build only follows stable."""
    installed = version(current)
    if not installed:
        raise UpdateError('Unknown installed version.')
    best, result = installed, None
    for release in releases:
        tag = release.get('tag_name', '')
        number = version(tag)
        if release.get('draft') or not number or number <= best:
            continue
        if installed[3] and (not number[3] or release.get('prerelease')):
            continue
        for asset in release.get('assets', []):
            if asset.get('name') == ASSET and asset.get('state') == 'uploaded':
                best, result = number, (tag, asset)
                break
    return result


class SecureRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not newurl.lower().startswith('https://'):
            raise UpdateError('GitHub returned an insecure download link.')
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def request(url):
    req = urllib.request.Request(url, headers={'User-Agent': 'Groovy-Edition-Updater'})
    return urllib.request.build_opener(SecureRedirect()).open(req, timeout=20)


def check_release(current):
    with request(f'https://api.github.com/repos/{REPO}/releases?per_page=50') as response:
        releases = json.loads(response.read(4*1024*1024))
    result = latest(releases, current)
    if result:
        _, asset = result
        if not re.fullmatch(r'sha256:[0-9a-f]{64}', asset.get('digest') or ''):
            raise UpdateError('The Windows ZIP has no GitHub checksum yet. Try again later.')
        if not 0 < asset['size'] <= MAX_DOWNLOAD:
            raise UpdateError('Unexpected Windows download size.')
    return result


def progress(percent, message):
    print(f'STEP|{percent}|{message}', flush=True)


def download(response, path, size, digest, check):
    received, last = 0, -1
    h = hashlib.sha256()
    with path.open('xb') as f:
        while chunk := response.read(512*1024):
            check()
            received += len(chunk)
            if received > size:
                raise UpdateError('Download exceeded the expected size.')
            f.write(chunk)
            h.update(chunk)
            percent = 65*received//size
            if percent != last:
                progress(percent, 'Downloading the Windows update')
                last = percent
    if received != size or 'sha256:'+h.hexdigest() != digest:
        raise UpdateError('The download failed verification. Nothing was installed.')


def member(entry):
    name = entry.orig_filename
    parts = name.split('/')
    if (len(parts) < 2 or parts[0] != APP or parts[1] not in PACKAGE
            or (parts[1] != 'Data' and len(parts) != 2)
            or stat.S_ISLNK(entry.external_attr >> 16)
            or any(p in ('', '.', '..') or os.path.isreserved(p)
                   or any(c in p for c in '\\:\x00') for p in parts)):
        raise UpdateError('Unexpected file in the Windows package.')
    return Path(*parts[1:])


def extract(path, new, check):
    with zipfile.ZipFile(path) as archive:
        entries = archive.infolist()
        total = sum(x.file_size for x in entries)
        if len(entries) > 30000 or total > MAX_INSTALLED:
            raise UpdateError('Unexpected package size.')
        if shutil.disk_usage(new.parent).free < total+128*1024**2:
            raise UpdateError('Please free more space for the update.')
        for i, entry in enumerate(entries):
            check()
            dest = new/member(entry)
            dest.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(entry) as src, dest.open('xb') as out:
                while chunk := src.read(1024*1024):
                    check()
                    out.write(chunk)
            if i % 128 == 0:
                progress(65+20*i//len(entries), 'Unpacking the verified update')
    required = [*PACKAGE[:3], 'Data/bin/'+EXE, 'Data/bin/boomstick_pad.dll',
                'Data/Source.zip', 'Data/Runtime/python.exe', 'Data/Runtime/offline.py',
                'Data/Runtime/payload.json', 'Data/Runtime/updates.py']
    if not all((new/item).is_file() for item in required):
        raise UpdateError('The Windows ZIP is missing required files.')


def linked(path):
    return path.is_symlink() or path.is_junction()


def payload(root):
    return json.loads((root/'Data/Runtime/payload.json').read_bytes())


def refresh_game(root, new, check):
    """Content-compatible updates only need the new executable and its index row."""
    installed, target = root/'Boomstick', new/'Boomstick'
    if linked(installed) or linked(root/'Data'):
        raise UpdateError('Use a fresh folder to update a linked installation.')
    if not installed.exists():
        return
    if not (installed/INDEX).is_file() or not (installed/'game/Default.xbe').is_file():
        raise UpdateError('Repair your game installation before updating.')
    rows = (installed/INDEX).read_text(encoding='utf-8').splitlines()
    if not rows or rows[0] != 'Boomstick offline v1':
        raise UpdateError('Unrecognized game installation. Use a fresh folder.')
    incoming = payload(new)
    if payload(root)['content'] == incoming['content']:
        progress(89, 'Updating game files')
        target.mkdir()
        binary = target/EXE
        shutil.copyfile(new/'Data/bin'/EXE, binary)
        with binary.open('rb') as f:
            digest = hashlib.file_digest(f, 'sha256').hexdigest()
        locations = [i for i, line in enumerate(rows) if line.startswith(EXE+'\t')]
        if len(locations) != 1 or digest != incoming['game']:
            raise UpdateError('Game verification failed. The installation has not changed.')
        rows[locations[0]] = f'{EXE}\t{binary.stat().st_size}\t{digest}'
        (target/INDEX).write_text('\n'.join(rows)+'\n', newline='\n', encoding='utf-8')
        return
    # Rebuild in staging from the player's existing verified copy, never in place.
    if shutil.disk_usage(root).free < 6*1024**3:
        raise UpdateError('This update needs 6 GB free to rebuild game content.')
    progress(86, 'Rebuilding content from your copy')
    runtime = new/'Data/Runtime'
    args = [runtime/'python.exe','-I','-B','-u','-X','utf8',runtime/'offline.py',
            '--install',installed/'game']
    def show_setup(stream):
        for line in stream:
            parts=line.rstrip().split('|',2)
            if len(parts)==3 and parts[0]=='STEP' and parts[1].isdigit():
                progress(86 + min(100,int(parts[1]))*12//100, parts[2])
    with subprocess.Popen(args, cwd=new, stdout=subprocess.PIPE, encoding='utf-8', errors='replace',
                          creationflags=subprocess.CREATE_NO_WINDOW) as proc:
        # Keep Cancel responsive even when a long conversion prints nothing.
        output=threading.Thread(target=show_setup,args=(proc.stdout,))
        output.start()
        try:
            while proc.poll() is None:
                check()
                time.sleep(.2)
        finally:
            if proc.poll() is None:
                (new/'Data'/('cancel-'+str(proc.pid))).touch()
            output.join()
        if proc.wait() or not (target/INDEX).is_file():
            raise UpdateError('Content rebuild failed. Your current game is unchanged.')
    if (installed/'xbox_kernel.log').is_file() and not linked(installed/'xbox_kernel.log'):
        shutil.copyfile(installed/'xbox_kernel.log',target/'xbox_kernel.log')


def stage(root, tag, asset, check):
    if os.environ.get('RECOMPLAUNCHER_DATA'):
        raise UpdateError('Use RecompLauncher to update managed installs.')
    if shutil.disk_usage(root).free < asset['size']*2+128*1024**2:
        raise UpdateError('Please free more space on the launcher drive.')
    # Retain only completed workspaces. Failed downloads cannot affect the live tree.
    with tempfile.TemporaryDirectory(prefix='.staging-', dir=root, ignore_cleanup_errors=True) as tmp:
        work = Path(tmp)
        archive, new = work/'download.zip', work/'new'
        with request(f'https://github.com/{REPO}/releases/download/{tag}/{ASSET}') as response:
            download(response, archive, asset['size'], asset['digest'], check)
        extract(archive, new, check)
        archive.unlink()
        refresh_game(root, new, check)
        log = root/'Data/Setup.log'
        if log.is_file() and not linked(log) and not (new/'Data/Setup.log').exists():
            shutil.copyfile(log, new/'Data/Setup.log')
        # Neither live nor incoming runtime may be locked during the swap.
        runner = work/'runner'
        runner.mkdir()
        for src in RUNTIME.iterdir():
            if src.is_file() and (src.suffix in ('.dll','.pyd','._pth') or
                                  src.name in ('python.exe','python313.zip','updates.py')):
                shutil.copyfile(src, runner/src.name)
        check()
        progress(100,'Ready to restart')
        completed = work.with_name(work.name.replace('.staging-', '.update-'))
        work.rename(completed)
        return completed.name


def replace(root, work, restart):
    new, backup = work/'new', work/'previous'
    backup.mkdir()
    paths = list(PACKAGE)
    if (new/'Boomstick/game').is_dir():
        paths.append('Boomstick')
    elif (new/'Boomstick').is_dir():
        paths.extend(['Boomstick/'+EXE, 'Boomstick/'+INDEX])
    moves = []
    try:
        for rel in paths:
            live, saved = root/rel, backup/rel
            if linked(live) or linked(live.parent) or linked(new/rel):
                raise UpdateError('Linked files cannot be replaced.')
            if live.exists():
                saved.parent.mkdir(exist_ok=True)
                live.rename(saved)
                moves.append((saved, live))
            (new/rel).rename(live)
            moves.append((live, new/rel))
        restart('--updated')
    except Exception:
        for current, previous in reversed(moves):
            current.rename(previous)
        raise


def apply(pid):
    work, root = RUNTIME.parent, RUNTIME.parent.parent
    if (not re.fullmatch(r'\.update-[a-z0-9_]{8,32}', work.name)
            or RUNTIME.name != 'runner' or Path.cwd().resolve() != root or pid <= 0
            or os.environ.get('RECOMPLAUNCHER_DATA')):
        raise UpdateError('Invalid installer location.')
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.OpenProcess.restype = ctypes.c_void_p
    handle = kernel.OpenProcess(0x100000, 0, pid)  # SYNCHRONIZE
    if handle:
        try:
            if kernel.WaitForSingleObject(ctypes.c_void_p(handle), 30000) != 0:
                raise UpdateError('Launcher is still open.')
        finally:
            kernel.CloseHandle(ctypes.c_void_p(handle))
    elif ctypes.get_last_error() != 87:  # Process already exited.
        raise UpdateError('Could not wait for the launcher.')
    def restart(status):
        subprocess.Popen([root/LAUNCHER, status], cwd=root)
    try:
        replace(root, work, restart)
    except Exception:
        restart('--update-failed')
        raise


def main(args):
    if len(args)==2 and args[0]=='--apply':
        apply(int(args[1]))
        return
    root = RUNTIME.parent.parent
    cancel = root/'Data'/('cancel-'+str(os.getpid()))
    def check():
        if cancel.exists():
            raise UpdateError('Update cancelled.')
    if len(args) not in (2,3) or args[0] not in ('--stage','--check'):
        raise UpdateError('Invalid update request.')
    release = check_release(args[1])
    check()
    if args[0]=='--check':
        print('NEW|'+release[0] if release else 'CURRENT|'+args[1])
    elif not release or release[0]!=args[2]:
        raise UpdateError('The release changed. Check for updates again.')
    else:
        print('READY|'+stage(root,*release,check))


if __name__=='__main__':
    try:
        main(sys.argv[1:])
    except Exception as exc:
        if isinstance(exc,UpdateError):
            reason = str(exc)
        elif isinstance(exc,urllib.error.HTTPError) and exc.code in (403,429):
            reason = 'GitHub has limited requests. Please try again later.'
        elif isinstance(exc,(urllib.error.URLError,ConnectionError,TimeoutError)):
            reason = 'Couldn’t reach GitHub. Check your connection and try again.'
        else:
            reason = 'Update failed. Check free space and write access or try again later.'
        print('ERROR|'+reason,flush=True)
        sys.exit(1)
