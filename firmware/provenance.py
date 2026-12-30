import hashlib, subprocess
from pathlib import Path

# Keep in sync with the repo dirs firmware/build.py reads.
SOURCE_DIRS = ('firmware', 'card')
SOURCE_FILES = ('research/sunlit-foliage/make_tables.py', 'research/sunlit-foliage/measure-ramp.mjs')
EP1_SRC = 'firmware/src/ep1'
EP1_MODULES = ('firmware/ep1.mjs', 'firmware/ep1_container.mjs', 'firmware/ep1_patch.mjs',
               'spectra/src/data/camera-labels.json')
SHARED = ('firmware/VERSION', 'firmware/build.py', 'firmware/oe_container.py', 'firmware/provenance.py')
SKIP_DIR_NAMES = {'__pycache__'}
SKIP_SUFFIXES = {'.pyc'}


def git_files(repo: Path, dirs=SOURCE_DIRS, names=SOURCE_FILES):
    """Tracked and untracked files, gitignored ones left out, so build outputs under firmware/ do not count.
    None outside a git checkout."""
    try:
        r = subprocess.run(['git', 'ls-files', '-z', '-co', '--exclude-standard', '--', *dirs, *names],
                           cwd=repo, capture_output=True)
    except OSError:
        return None
    if r.returncode or not (repo / '.git').exists():
        return None
    return [repo / n for n in r.stdout.decode().split('\0') if n and (repo / n).is_file()]


def source_files(repo: Path, model='E147'):
    repo = Path(repo)
    if model == 'E068':
        dirs, names = (EP1_SRC,), SHARED + EP1_MODULES
    elif model == 'E147':
        dirs, names = SOURCE_DIRS, SOURCE_FILES
    else:
        raise ValueError(f'unknown model: {model}')
    files = git_files(repo, dirs, names)
    if files is None:
        files = [p for d in dirs for p in (repo / d).rglob('*') if p.is_file()]
        files.extend(repo / name for name in names if (repo / name).is_file())
    if model == 'E147':
        files = [p for p in files if p.relative_to(repo).as_posix() not in EP1_MODULES
                 and repo / EP1_SRC not in p.parents]
    files = [p for p in files
             if not SKIP_DIR_NAMES & set(p.relative_to(repo).parts) and p.suffix not in SKIP_SUFFIXES]
    return sorted(files, key=lambda p: p.relative_to(repo).as_posix())


def source_digest(repo: Path, model='E147') -> str:
    repo = Path(repo)
    h = hashlib.sha256()
    for p in source_files(repo, model):
        h.update(p.relative_to(repo).as_posix().encode() + b'\0')
        h.update(hashlib.sha256(p.read_bytes()).digest())
    return h.hexdigest()
