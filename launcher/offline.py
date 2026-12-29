"""Private Windows worker. Never invoke an installed Python or a system FFmpeg."""
import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile
import time
import traceback
import zipfile

from disc import DiscError, import_game

BIN = Path(__file__).resolve().parent
DATA = BIN.parent
ROOT = DATA.parent
MANAGED = bool(os.environ.get('RECOMPLAUNCHER_DATA'))
STORAGE = Path(os.environ['RECOMPLAUNCHER_DATA']).resolve() if MANAGED else ROOT
LIBRARY = STORAGE / 'Boomstick'
WORK = STORAGE if MANAGED else DATA
EASY_SETUP = sys.argv[1:2] == ['--prepare']
READY = 'prepared.json'
EXE = 'evil_dead_recomp.exe'
CANCEL = WORK / ('cancel-' + str(os.getpid()))
INDEX = 'installation.tsv'
BANNER = 'Boomstick offline v1'
TOOLS = {
    'build_ash_model.py': (35, 'Preparing Ash'),
    'build_jason_arcade.py': (39, 'Preparing bonus content'),
    'build_crystal_lake.py': (43, 'Preparing bonus content'),
    'build_stage_lights.py': (51, 'Preparing lighting'),
    'build_ash_costume.py': (54, 'Preparing costumes'),
    'build_costume_preview.py': (66, 'Building wardrobe previews'),
    'bake_wardrobe_detail.py': (69, 'Finishing costumes'),
    'build_museum_gallery.py': (76, 'Installing museum exhibits'),
    'release/media.py': (85, 'Preparing dialogue and movies')
}


class Cancelled(Exception):
    pass


class WrongCopy(DiscError):
    pass


def check():
    if CANCEL.exists():
        raise Cancelled()


last = None
def progress(step, text):
    global last
    if last != (step, text):
        line = f"progress {step/100:g} {text}" if EASY_SETUP else f"STEP|{step}|{text}"
        print(line, flush=True)
        last = step, text


def digest(file):
    with file.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def child():
    tool = sys.argv[2]
    if tool not in TOOLS:
        raise ValueError('Unknown tool')
    root = Path.cwd() / 'tools'
    sys.path.insert(0, str(root))
    sys.argv = [str(root / tool), *sys.argv[3:]]
    runpy.run_path(sys.argv[0], run_name='__main__')


def movie_paths(manifest):
    # Keep the 4:3-only documentary and both regions of each
    # story and frontend movie. Check each file, not just the final count.
    paths = {Path(name).relative_to('XMV').with_suffix('.wmv')
             for name in manifest if name.startswith('XMV/') and name.lower().endswith('.xmv')}
    paths.update((Path('CrystalLakeOpening.wmv'), Path('CrystalLakeRevival.wmv')))
    for outfit in ('ashley', 'ashley-ash', 'crystal', 'deadite', 'elm', 'king', 'latverian',
                   'medieval', 'presidential', 'royal', 'smart'):
        paths.add(Path('crystal-lake') / f'opening-{outfit}.wmv')
    for actor in ('ashley', 'deadite'):
        paths.add(Path('crystal-lake') / f'revival-{actor}.wmv')
    return paths


def bonus_file(path):
    # The installer and Verify Files can be used before the encounter unlocks.
    return 'crystal-lake' in path.parts or path.name.lower().startswith(('crystal', 'jason'))


def check_movies(media, movies):
    for relative in sorted(movies):
        path = media / relative
        if not path.is_file() or not path.stat().st_size:
            if bonus_file(relative):
                raise DiscError('Bonus movie conversion failed. Please retry.')
            raise DiscError(f'Movie conversion failed for {relative}. Please retry.')


def prepare(stage, log, movies):
    sys.path.insert(0, str(stage / 'tools/release'))
    import setup_game
    def execute(tool, *args):
        check()
        step, label = TOOLS[tool]
        progress(step, label)
        print(label, file=log, flush=True)
        command = [sys.executable, '-I', '-B', '-u', '-X', 'utf8', __file__, '--tool', tool, *args]
        with subprocess.Popen(command, cwd=stage, stdin=subprocess.DEVNULL, stdout=log,
                              stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW) as proc:
            count = 0
            while proc.poll() is None:
                if CANCEL.exists():
                    proc.terminate()
                    proc.wait()
                    raise Cancelled()
                if tool == 'release/media.py':
                    # The soundtrack and movies are built locally, one at a time.
                    current = min(len(movies), len(list((stage/'media').rglob('*.wmv'))))
                    if current != count:
                        count = current
                        progress(85 + current * 10 // len(movies), f'Preparing movies  ·  {current} of {len(movies)}')
                time.sleep(.2)
            if proc.returncode:
                raise DiscError(label + ' failed. See Setup.log for details.')
    setup_game.prepare(execute)


def index(base):
    with (base/INDEX).open(encoding='utf-8') as file:
        if file.readline().rstrip() != BANNER:
            raise DiscError('Unrecognized installation. Extract the launcher into a new folder.')
        for line in file:
            name, length, value = line.rstrip().split('\t')
            path = (base/name).resolve()
            if not path.is_relative_to(base):
                raise DiscError('Unexpected installation path.')
            yield path, int(length), value


def verify():
    entries = list(index(LIBRARY))
    total = sum(size for _, size, _ in entries)
    if not total:
        raise DiscError('Game files are missing.')
    done = 0
    for path, size, value in entries:
        check()
        if not path.is_file() or path.stat().st_size != size or digest(path) != value:
            if bonus_file(path.relative_to(LIBRARY)):
                raise DiscError('Missing or changed bonus content. Reimport the game to repair it.')
            raise DiscError('Missing or changed file: ' + path.name + '. Reimport the game to repair it.')
        done += size
        progress(min(100, done*100//total), 'Checking installed files')


def built(version):
    """Only accept a completed import for this content revision."""
    try:
        if json.loads((LIBRARY/READY).read_bytes()) != version:
            return False
        entries = list(index(LIBRARY))
        return (len(entries) >= 891 and (LIBRARY/'game/Default.xbe').is_file()
                and all(p.is_file() and p.stat().st_size == n for p, n, _ in entries))
    except (OSError, ValueError, DiscError):
        return False


def install(source, log):
    progress(1, 'Checking the game disc')
    # A cancelled process can stop between the two directory renames.
    rollback = STORAGE/'Boomstick.previous'
    if MANAGED and not LIBRARY.exists() and rollback.is_dir() and not (
            rollback.is_symlink() or rollback.is_junction()) and (rollback/READY).is_file():
        rollback.rename(LIBRARY)
    if LIBRARY.is_symlink() or LIBRARY.is_junction() or (LIBRARY.exists() and
            (not (LIBRARY/INDEX).is_file() or not (LIBRARY/INDEX).read_bytes().startswith(BANNER.encode()+b'\n'))):
        raise DiscError('The Boomstick folder is already in use. Extract the launcher into a new folder.')
    if len(str(STORAGE)) > 135:
        raise DiscError('Move the launcher to a shorter folder path, such as C:\\Games\\Evil Dead.')
    hashes = json.loads((BIN/'payload.json').read_bytes())
    # A game executable or documentation update alone needs no new import.
    version = {'content': hashes['content']} if MANAGED else None
    reuse = EASY_SETUP and built(version)
    if source is None:
        if reuse:
            progress(100, 'Already built')
            return
        source = LIBRARY/'game'
        if not (source/'Default.xbe').is_file():
            raise WrongCopy('Choose the U.S. Xbox ISO, XISO or extracted folder to set up the game.')
    if shutil.disk_usage(STORAGE).free < 6 * 1024**3:
        raise DiscError('Make at least 6 GB available on the launcher drive and try again.')
    exe = DATA/'bin'/EXE
    package = DATA/'Source.zip'
    if digest(exe) != hashes['game'] or digest(package) != hashes['source']:
        raise DiscError('The launcher package is incomplete. Extract a fresh copy of the entire ZIP.')
    # RecompLauncher clears its scratch directory even after a forced cancel.
    scratch = ROOT/'.recomplauncher-tmp'
    parent = scratch if EASY_SETUP and scratch.is_dir() else WORK
    with tempfile.TemporaryDirectory(prefix='import-', dir=parent, ignore_cleanup_errors=True) as temp:
        stage = Path(temp)
        with zipfile.ZipFile(package) as source_zip:
            prefix = "EvilDead-Boomstick-Source/"
            manifest = json.loads(source_zip.read(prefix + "recomp/disc.json"))
            try:
                # Pin Verify Files to the exact XBE imported from this disc.
                manifest['Default.xbe'] = import_game(source, stage/'game', manifest, progress, check)
                print('Verified U.S. Xbox Default.xbe SHA-256', manifest['Default.xbe'], file=log, flush=True)
            except DiscError as e:
                raise WrongCopy(str(e)) from e
            # A newly selected copy must pass all checks before we reuse its data.
            if reuse and digest(LIBRARY/'game/Default.xbe') == manifest['Default.xbe']:
                progress(100, 'Already built')
                return
            check()
            progress(32, 'Unpacking the game tools')
            for entry in source_zip.infolist():
                check()
                if not entry.filename.startswith(prefix):
                    raise ValueError('Unknown source layout')
                name = entry.filename[len(prefix):]
                if not name.startswith(('src/', 'media/', 'assets/', 'tools/','recomp/')):
                    continue
                target = (stage/name).resolve()
                if not target.is_relative_to(stage) or target.drive != stage.drive:
                    raise ValueError("Invalid package path")
                target.parent.mkdir(parents=True, exist_ok=True)
                with source_zip.open(entry) as src, target.open('xb') as dst:
                    shutil.copyfileobj(src, dst, 1024**2)
        # Prevent the helper from writing outside its private staging area.
        os.environ['TEMP'] = os.environ['TMP'] = str(stage)
        movies = movie_paths(manifest)
        prepare(stage, log, movies)
        check_movies(stage/'media', movies)
        ready = stage/'ready'
        ready.mkdir()
        for part in ('media', 'game'):
            (stage/part).rename(ready/part)
        if not MANAGED:
            shutil.copyfile(exe, ready/EXE)
        files = sorted(p for p in ready.rglob('*') if p.is_file())
        with (ready/INDEX).open('w', newline='\n', encoding='utf-8') as out:
            print(BANNER, file=out)
            for i, path in enumerate(files):
                check()
                progress(96 + (i*3//len(files)), 'Checking game data')
                name = path.relative_to(ready).as_posix()
                h = manifest.get(name.removeprefix('game/')) if name.startswith('game/') else None
                print(name, path.stat().st_size, h or digest(path), sep='\t', file=out)
        check()
        if MANAGED:
            (ready/READY).write_text(json.dumps(version), encoding='utf-8')
        previous = None
        if LIBRARY.exists():
            previous = rollback if MANAGED else ROOT/('Boomstick-backup-' + str(time.time_ns()))
            if MANAGED and previous.exists():
                # Never overwrite a backup or discard files left by the player.
                previous.rename(STORAGE/('Boomstick-backup-' + str(time.time_ns())))
            LIBRARY.rename(previous)
        try:
            ready.rename(LIBRARY)
        except OSError:
            if previous:
                previous.rename(LIBRARY)
            raise
        if previous and MANAGED:
            previous.rename(STORAGE/('Boomstick-backup-' + str(time.time_ns())))
        progress(100, 'Ready to play')


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    os.environ['PATH'] = os.pathsep.join((str(BIN), str(Path(os.environ['SystemRoot'])/'System32')))
    os.environ['IMAGEIO_FFMPEG_EXE'] = str(next((BIN/'packages/imageio_ffmpeg/binaries').glob('*.exe')))
    os.environ['OPENBLAS_NUM_THREADS'] = '1'
    os.environ['PYTHONIOENCODING'] = 'utf-8'
    try:
        with (WORK/'Setup.log').open('w', encoding='utf-8') as log:
            try:
                if sys.argv[1:] == ['--verify']:
                    verify()
                elif len(sys.argv) == 3 and sys.argv[1] == '--install':
                    install(Path(sys.argv[2]), log)
                elif EASY_SETUP and MANAGED and len(sys.argv) in (2, 3):
                    install(Path(sys.argv[2]) if len(sys.argv) == 3 else None, log)
                else:
                    raise DiscError("Please open Evil Dead Launcher.exe.")
            except Exception:
                traceback.print_exc(file=log)
                raise
    except Cancelled:
        print('CANCELLED')
        return 2
    except DiscError as exc:
        prefix = 'wrong-input game ' if EASY_SETUP and isinstance(exc, WrongCopy) else 'ERROR|'
        print(prefix + str(exc))
        return 1
    except PermissionError:
        print('ERROR|Close the game and make sure the launcher folder is writable.')
        return 1
    except Exception:
        print('ERROR|Setup could not finish. See Setup.log for details.')
        return 1
    finally:
        CANCEL.unlink(missing_ok=True)
    if not EASY_SETUP:
        print('DONE')
    return 0


if __name__ == '__main__':
    if sys.argv[1:2] == ['--tool']:
        child()
    else:
        sys.exit(main())
