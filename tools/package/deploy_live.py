"""Put this checkout's build and its gamedata overlay, loose and as the archive of a release, into the installed game
(tools/places.py), or the install given.

Every file goes in by rename from a temp copy next to it, so a hardlink shared with the live game is
replaced, never written through. Content bundles are deployed separately by deploy_dead_air_x64_content.ps1.
"""
import filecmp
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(REPO, 'tools'))
from places import find  # noqa: E402

DST = str(find('game'))
RUNTIME_LIST = 'packaging/dead-air-x64/installer/runtime-files.txt'
ARCHIVE = 'xtra_dead_air_x64.xdb0'


def put(src, dst):
    # A file the install holds already, byte for byte, is left alone: a program that has it loaded (the editor
    # holds the game's runtime libraries) would refuse its replacement.
    if os.path.isfile(dst) and filecmp.cmp(src, dst, shallow=False):
        return
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    tmp = dst + '.deploy-part'
    shutil.copyfile(src, tmp)
    os.replace(tmp, dst)


def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def dropped_runtime_files(current):
    # Every name a committed version of the list carried and this one does not. The installer removes
    # what the version before it shipped; a deploy, which may follow any version, what any of them did.
    log = subprocess.run(['git', '-C', REPO, 'log', '--format=', '-p', '--', RUNTIME_LIST],
                         capture_output=True, text=True, check=True).stdout
    ever = {l[1:].strip() for l in log.splitlines() if l[:1] in '+-' and not l.startswith(('+++', '---'))}
    return sorted(n for n in ever if n and not n.startswith('#') and n not in current)


def remove_runtime_file(name, current):
    # A file that replaced an original x86 one gets the original back, as the installer does; its symbols go either way,
    # unless a program of today has them by that name.
    dst = os.path.join(DST, name)
    symbols = os.path.splitext(dst)[0] + '.pdb'
    gone = os.path.isfile(symbols) and os.path.splitext(name)[0] not in {os.path.splitext(n)[0] for n in current}
    if gone:
        os.remove(symbols)
    control = os.path.join(DST, '.dead-air-x64')
    originals = os.path.join(control, 'original-files.txt')
    backup = os.path.join(control, 'backup-x86', name)
    if os.path.isfile(originals) and name in {l.strip() for l in open(originals, encoding='utf-8-sig')} \
            and os.path.isfile(backup):
        # Restored by an earlier run already: nothing to retire.
        if os.path.isfile(dst) and filecmp.cmp(backup, dst, shallow=False):
            return gone
        put(backup, dst)
        return True
    if os.path.isfile(dst):
        os.remove(dst)
        gone = True
    return gone


def main():
    # (Another install - the QA rig - as the one argument.)
    global DST
    if len(sys.argv) > 1:
        default, DST = DST, sys.argv[1]
        # A flag is no install: `--help` once became a folder of that name holding the whole build.
        if DST.startswith('-') or not os.path.isdir(DST):
            sys.exit(f'deploy_live.py [install folder]: {DST!r} is not a folder; the default is {default}')
    rel_bin = os.path.join(REPO, 'bin', 'x64', 'Release')
    names = [l.strip() for l in open(os.path.join(REPO, RUNTIME_LIST), encoding='utf-8')
             if l.strip() and not l.startswith('#')]
    retired = [name for name in dropped_runtime_files(set(names)) if remove_runtime_file(name, names)]
    n, missing = 0, []
    for name in names:
        src = os.path.join(rel_bin, name)
        if not os.path.isfile(src):
            missing.append(name)
            continue
        put(src, os.path.join(DST, name))
        n += 1
    # The symbols of what is installed, so a crash log has names
    for name in names:
        symbols = os.path.splitext(name)[0] + '.pdb'
        if os.path.isfile(os.path.join(rel_bin, symbols)):
            put(os.path.join(rel_bin, symbols), os.path.join(DST, symbols))
    over = os.path.join(REPO, 'packaging', 'dead-air-x64', 'compatibility', 'gamedata')
    m = 0
    deployed = []
    for dp, _, fs in os.walk(over):
        for f in fs:
            src = os.path.join(dp, f)
            rel = os.path.relpath(src, over).replace('\\', '/')
            deployed.append(rel)
            dst = os.path.join(DST, 'gamedata', rel)
            if not os.path.isfile(dst) or sha(src) != sha(dst):
                put(src, dst)
                m += 1
    # Files the overlay put in before and no longer has go with it (the manifest of the previous deploy).
    manifest = os.path.join(DST, 'gamedata', '.overlay-manifest.txt')
    removed = 0
    if os.path.isfile(manifest):
        current = set(deployed)
        for rel in (l.strip() for l in open(manifest, encoding='utf-8')):
            dst = os.path.join(DST, 'gamedata', rel)
            if rel and rel not in current and os.path.isfile(dst):
                os.remove(dst)
                removed += 1
                # A folder the removal leaves empty goes too, up to gamedata itself.
                folder = os.path.dirname(dst)
                while os.path.normcase(folder) != os.path.normcase(os.path.join(DST, 'gamedata')) and not os.listdir(folder):
                    os.rmdir(folder)
                    folder = os.path.dirname(folder)
    with open(manifest + '.part', 'w', encoding='utf-8') as out:
        out.write('\n'.join(sorted(deployed)) + '\n')
    os.replace(manifest + '.part', manifest)
    print(f'runtime files {n}, missing {missing}, retired {retired}, overlay files updated {m}, removed {removed}')
    print(f'archive of the overlay: {overlay_archive()}')
    print(f'official modules: {official_modules()}')
    # verify
    bad = [nm for nm in names if os.path.isfile(os.path.join(rel_bin, nm)) and sha(os.path.join(rel_bin, nm)) != sha(os.path.join(DST, nm))]
    print('sha mismatches:', bad)


def overlay_archive():
    # A file the overlay no longer has would come back out of the archive of the installation. The QA rig has no such
    # archive, only the loose files.
    dst = os.path.join(DST, 'database', ARCHIVE)
    if not os.path.isfile(dst):
        return 'none here'
    subprocess.run(['pwsh', '-NoProfile', '-File', os.path.join(REPO, 'tools', 'package', 'build_dead_air_x64_installer.ps1'),
                    '-CompatibilityArchiveOnly'], check=True, stdout=subprocess.DEVNULL)
    built = os.path.join(REPO, 'build', 'installer', ARCHIVE)
    put(built, dst)
    os.remove(built)
    return f'{os.path.getsize(dst)} bytes'


def official_modules():
    # The official modules of addons\, built by the editor as a release builds them; each one
    # replaces its folder under modules\ whole, every other module stays.
    addons = os.path.join(REPO, 'addons')
    if not os.path.isdir(addons):
        return []
    with tempfile.TemporaryDirectory(prefix='official-') as stage:
        subprocess.run(['pwsh', '-NoProfile', '-File', os.path.join(REPO, 'tools', 'package', 'build_official_modules.ps1'),
                        '-Out', stage], check=True, stdout=subprocess.DEVNULL)
        built = os.path.join(stage, 'modules')
        ids = sorted(n for n in os.listdir(built)
                     if not n.startswith('.') and os.path.isfile(os.path.join(built, n, 'mod.ltx')))
        for module in ids:
            dst = os.path.join(DST, 'modules', module)
            part = dst + '.deploy-part'
            shutil.rmtree(part, ignore_errors=True)
            shutil.copytree(os.path.join(built, module), part)
            shutil.rmtree(dst, ignore_errors=True)
            os.replace(part, dst)
    return ids


if __name__ == '__main__':
    main()
