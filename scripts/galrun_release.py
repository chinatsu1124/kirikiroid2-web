"""Build and tag a GalRun release from the exact clean fork tip. Never deploy games."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

FORK = 'https://github.com/chinatsu1124/kirikiroid2-web.git'
BRANCH = 'refs/heads/galrun'
FILES = ('index.js', 'index.wasm', 'vlfs.js', 'assets.zip', 'jszip.min.js')
JSZIP = 'acc7e41455a80765b5fd9c7ee1b8078a6d160bbbca455aeae854de65c947d59e'
VCPKG = 'b1e15efef6758eaa0beb0a8732cfa66f6a68a81d'
WAVE = 'cpp/core/sound/win32/WaveImpl.cpp'
NAME = r'[0-9]{8}-[A-Za-z0-9_-]{1,60}'


def run(root, *args):
    subprocess.run(args, cwd=root, check=True)


def output(root, *args):
    return subprocess.check_output(args, cwd=root, text=True).strip()


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def clean(root):
    if output(root, 'git', 'status', '--porcelain', '--untracked-files=all', '--ignore-submodules=none'):
        raise ValueError(f'Uncommitted engine changes in {root}')
    if any(line[0] in '-+U' for line in output(root, 'git', 'submodule', 'status', '--recursive').splitlines()):
        raise ValueError('Initialize the pinned submodules first')
    return output(root, 'git', 'rev-parse', 'HEAD')


def tip(root):
    commit = clean(root)
    if output(root, 'git', 'symbolic-ref', 'HEAD') != BRANCH:
        raise ValueError('Run from the galrun branch')
    if output(root, 'git', 'ls-remote', FORK, BRANCH) != commit + '\t' + BRANCH:
        raise ValueError('Push galrun to the fork before releasing')
    return commit


def toolchain(root):
    vcpkg = Path(os.environ['VCPKG_ROOT'])
    sdk = output(root, 'em++', '--version').splitlines()[0]
    if ' 6.0.9 ' not in sdk or clean(vcpkg) != VCPKG:
        raise ValueError('Expected Emscripten 6.0.9 and the pinned vcpkg checkout')
    return dict(emscripten=sdk, vcpkg=VCPKG, cmake=output(root, 'cmake', '--version').splitlines()[0],
                ninja=output(root, 'ninja', '--version'), preset='Web Release Config')


def regression(root):
    tests = []
    for script in sorted((root/'tests/web').glob('*.test.mjs')):
        run(root, 'node', script)
        tests.append(script.name)
    run(root, 'node', 'tests/web/vlfs_block_cache.test.mjs', 'out/web/release/vlfs.js')
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp)/'fonts'
        run(root, 'c++', '-std=c++17', 'tests/web/font_names_test.cpp', '-o', exe)
        run(root, exe)
    lock = Path('/mnt/d/mangekyo_data/agent_work/control/browser_lock.sh')
    prefix = ['bash', lock, 'kr2-release', '5'] if lock.is_file() else []
    run(root, *prefix, 'python3', 'tests/web/check_wave_queue.py', WAVE)
    run(root, *prefix, 'python3', 'tests/web/check_bpg.py')
    return tests + ['built-vlfs', 'font_names_test.cpp', 'check_wave_queue.py', 'check_bpg.py']


def archive(repo, src, dest, jszip, note, previous, targets):
    commit = tip(repo)
    tag = dest.name
    if not re.fullmatch(NAME, tag) or not note.strip() or not previous or not targets:
        raise ValueError('Missing version, release note, rollback version or targets')
    if dest.exists() or output(repo, 'git', 'ls-remote', FORK, 'refs/tags/' + tag):
        raise ValueError('Version already exists')
    if sha(jszip) != JSZIP or clean(src) != commit:
        raise ValueError('Wrong JSZip 3.10.1 or source revision')
    tools = toolchain(src)
    tools['source_date_epoch'] = os.environ['SOURCE_DATE_EPOCH']
    checks = regression(src)
    if 'web_release_asset_pair.test.mjs' not in checks:
        raise ValueError('Missing release regression suite')
    files = {name: src/'out/web/release'/name for name in FILES}
    files['jszip.min.js'] = jszip
    sums = {name: sha(path) for name, path in files.items()}
    if clean(src) != commit or tip(repo) != commit:
        raise ValueError('Source changed during build')
    manifest = dict(schema=1, fork=FORK, tag=tag, commit=commit, sha256=sums, tests=checks,
                    toolchain=tools, note=note, previous=previous, targets=targets,
                    submodules=output(src, 'git', 'submodule', 'status', '--recursive'))
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        stage = Path(tmp)/tag
        stage.mkdir()
        for name, source in files.items():
            shutil.copyfile(source, stage/name)
            if sha(stage/name) != sums[name]:
                raise ValueError('Artifact changed while archiving')
        shutil.copyfile(src/'LICENSE', stage/'LICENSE.txt')
        record = stage/'engine.json'
        record.write_text(json.dumps(manifest, ensure_ascii=False, indent=2)+'\n', encoding='utf8')
        message = 'GalRun ' + tag + '\n\nengine.json SHA256 ' + sha(record)
        stage.rename(dest)
    run(repo, 'git', 'tag', '-a', tag, commit, '-m', message)
    ref = 'refs/tags/' + tag
    run(repo, 'git', 'push', FORK, ref + ':' + ref)
    print('Archived', dest, commit, sums['index.wasm'])


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('version')
    ap.add_argument('--note', required=True)
    ap.add_argument('--previous', type=Path, required=True, help='Previous archived release directory')
    ap.add_argument('--targets', required=True, help='Processor and/or game IDs, with old versions')
    ap.add_argument('--test-only', action='store_true', help='Run a clean build and tests without archiving or tagging')
    ap.add_argument('--archive', type=Path, default=Path.home()/'work/kr2-releases')
    args = ap.parse_args()
    repo = Path(__file__).resolve().parents[1]
    commit = tip(repo)
    if not re.fullmatch(NAME, args.version):
        ap.error('Expected YYYYMMDD-name')
    before = args.previous.resolve()
    old = json.loads((before/'engine.json').read_text(encoding='utf8'))
    if set(old['sha256']) != set(FILES) or any(sha(before/n) != old['sha256'][n] for n in FILES):
        ap.error('Invalid rollback archive')
    if not re.fullmatch(NAME, old['tag']):
        ap.error('Invalid previous tag')
    ref = 'refs/tags/' + old['tag']
    tag_id = output(repo, 'git', 'rev-parse', ref)
    if (output(repo, 'git', 'ls-remote', '--refs', FORK, ref) != tag_id + '\t' + ref or
            output(repo, 'git', 'rev-parse', ref+'^{}') != old['commit'] or
            not output(repo, 'git', 'cat-file', 'tag', tag_id).endswith(
                'engine.json SHA256 ' + sha(before/'engine.json'))):
        ap.error('Rollback archive must match the remote annotated tag')
    run(repo, 'git', 'merge-base', '--is-ancestor', old['commit'], commit)
    dest = args.archive.resolve()/args.version
    if dest.exists() or output(repo, 'git', 'ls-remote', FORK, 'refs/tags/' + args.version):
        ap.error('Choose an unused version')
    toolchain(repo)
    epoch = output(repo, 'git', 'show', '-s', '--format=%ct', commit)
    os.environ.update(SOURCE_DATE_EPOCH=epoch, TZ='UTC', CCACHE_DISABLE='1')
    # No local build products, ignored files or untracked SDK headers enter this clone.
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp)/'src'
        run(repo, 'git', 'clone', '--quiet', '--shared', '--single-branch', '-b', 'galrun', repo, src)
        run(src, 'git', 'submodule', 'update', '--init', '--recursive')
        if clean(src) != commit:
            raise ValueError('Source revision changed')
        for asset in (src/'ui/cocos-studio').rglob('*'):
            if asset.is_file() and not asset.is_symlink():
                os.utime(asset, (int(epoch), int(epoch)))
        prefix = f'-ffile-prefix-map={src}=/kr2'
        run(src, 'cmake', '--preset', 'Web Release Config',
            '-DCMAKE_C_FLAGS='+prefix, '-DCMAKE_CXX_FLAGS='+prefix)
        run(src, 'cmake', '--build', 'out/web/release', '-j', os.environ.get('CMAKE_BUILD_PARALLEL_LEVEL', '6'))
        if args.test_only:
            print('Passed:', regression(src))
            return
        archive(repo, src, dest, before/'jszip.min.js', args.note, old['tag'], args.targets)


if __name__ == '__main__':
    main()
