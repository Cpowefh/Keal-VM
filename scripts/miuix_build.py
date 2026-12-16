#!/usr/bin/env python3
"""Miuix Android dependencies for the existing manual Termux build, not guest ART."""
from pathlib import Path
import hashlib, os, re, subprocess, sys, tempfile, zipfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / '.toolchain/miuix/artifacts'
LOCK = ROOT / 'scripts/miuix-deps.lock'
BUILD = ROOT / 'build-manual'
MAIN = ROOT / 'host-app/src/main'
SDK = Path(os.environ.get('ANDROID_SDK_ROOT', ROOT / '.toolchain/android-sdk'))
ANDROID = SDK / 'platforms/android-35/android.jar'
AAPT = os.environ.get('AAPT2', 'aapt2')
UI = BUILD / 'miuix'


def dependencies():
    CACHE.mkdir(parents=True, exist_ok=True)
    for entry in LOCK.read_text().splitlines():
        expected, name, url = entry.split()
        if Path(name).name != name or not url.startswith(('https://dl.google.com/dl/android/maven2/', 'https://repo.maven.apache.org/maven2/')):
            raise ValueError(name)
        path = CACHE / name
        if not path.exists():
            with tempfile.NamedTemporaryFile(dir=CACHE, delete=False) as tmp:
                part = Path(tmp.name)
            try:
                subprocess.run(['curl', '--fail', '--silent', '--show-error', '--location', '--proto', '=https',
                                '--max-time', '120', '--retry', '2', url, '-o', part], check=True)
                if hashlib.sha256(part.read_bytes()).hexdigest() != expected:
                    raise ValueError('Download hash mismatch: ' + name)
                part.replace(path)
            finally:
                part.unlink(missing_ok=True)
        if path.is_symlink() or hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            raise ValueError('UI dependency mismatch: ' + name)
        yield path


def run(*args):
    subprocess.run(list(map(str, args)), cwd=ROOT, check=True)


def host_identity(gradle):
    namespace = re.search(r"(?m)^\s*namespace\s+'([^']+)'", gradle)[1]
    app_id = re.search(r'(?m)^\s*applicationId\s+"([^"]+)"', gradle)[1]
    code = re.search(r'(?m)^\s*versionCode\s+(\d+)\s*$', gradle)[1]
    version = re.search(r'(?m)^\s*versionName\s+"([^"]+)"', gradle)[1]
    channel = re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+-(Release|Beta|Preview)', version)
    ids = {'Release': 'keal.vm', 'Beta': 'keal.vm.beta', 'Preview': 'keal.vm.preview'}
    if not channel or ids[channel[1]] != app_id:
        raise ValueError(f'Invalid channel: {version} / {app_id}')
    return namespace, app_id, version, code


def prepare():
    jars, overlays, namespaces = [], [], set()
    UI.mkdir(parents=True, exist_ok=True)
    for path in dependencies():
        if path.name in ('r8.jar', 'compose-plugin.jar'):
            continue
        if path.suffix == '.jar':
            jars.append(path)
            continue
        folder = UI / path.stem
        folder.mkdir(exist_ok=True)
        with zipfile.ZipFile(path) as lib:
            for item in lib.infolist():
                name = item.filename
                if item.is_dir():
                    continue
                if name == 'classes.jar' or (name.startswith('libs/') and name.endswith('.jar')):
                    jars.append(Path(lib.extract(item, folder)))
                elif name.startswith('res/'):
                    lib.extract(item, folder)
                elif name == 'jni/arm64-v8a/libandroidx.graphics.path.so':
                    (BUILD / 'lib/arm64-v8a/libandroidx.graphics.path.so').write_bytes(lib.read(item))
            if 'R.txt' in lib.namelist() and lib.read('R.txt').strip():
                namespaces.add(ET.fromstring(lib.read('AndroidManifest.xml')).attrib['package'])
        if (folder / 'res').is_dir():
            archive = folder / 'res.zip'
            run(AAPT, 'compile', '--dir', folder / 'res', '-o', archive)
            overlays.extend(['-R', archive])
    # Keep service discovery for Android coroutines; no host dependencies go into guest CLASSPATH.
    services = {}
    for jar in jars:
        with zipfile.ZipFile(jar) as z:
            for n in z.namelist():
                if n.startswith('META-INF/services/') and not n.endswith('/'):
                    services.setdefault(n, []).append(z.read(n))
    with zipfile.ZipFile(UI / 'services.zip', 'w') as z:
        for name, lines in services.items():
            z.writestr(name, b'\n'.join(lines))
    (UI / 'classpath').write_text(os.pathsep.join(map(str, jars)))
    gradle = (ROOT / 'host-app/build.gradle').read_text()
    namespace, app_id, version, code = host_identity(gradle)
    manifest = (MAIN / 'AndroidManifest.xml').read_text().replace('${applicationId}', app_id)
    manifest = manifest.replace('<manifest ', f'<manifest package="{app_id}" ', 1)
    (BUILD / 'AndroidManifest.xml').write_text(manifest)
    run(AAPT, 'compile', '--dir', MAIN / 'res', '-o', BUILD / 'compiled.flata')
    run(AAPT, 'link', '-I', ANDROID, '--manifest', BUILD / 'AndroidManifest.xml',
        '-o', BUILD / 'apk/keal_vm-unaligned.apk', '--min-sdk-version', '29', '--target-sdk-version', '35',
        '--custom-package', namespace, '--version-code', code, '--version-name', version, '--auto-add-overlay', '--java', UI / 'gen',
        '--extra-packages', ':'.join(sorted(namespaces)), *overlays, '-R', BUILD / 'compiled.flata')
    run('javac', '--release', '8', '-d', BUILD / 'classes', *sorted((UI / 'gen').rglob('R.java')))
    print('Miuix host libraries:', len(jars), 'resource packages:', len(namespaces), 'version:', version, code)


if __name__ == '__main__':
    if sys.argv[1:] == ['--fetch']:
        list(dependencies())
    elif not sys.argv[1:]:
        prepare()
    else:
        raise SystemExit('usage: miuix_build.py [--fetch]')
