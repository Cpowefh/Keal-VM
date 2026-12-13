#!/usr/bin/env python3
"""A diagnostic must refuse before compiling/spawning against a canonical root."""
from pathlib import Path
import fcntl,subprocess,sys,uuid
r=Path(__file__).resolve().parents[1]
lockfile=r/'diagnostics/apex-service-20261203/canonical-regression.lock'
lockfile.parent.mkdir(parents=True,exist_ok=True)
lock=lockfile.open('a')
owned=False
try:
    try:fcntl.flock(lock.fileno(),fcntl.LOCK_EX|fcntl.LOCK_NB);owned=True
    except BlockingIOError:pass # canonical parent already owns it
    tag='lock-negative-'+uuid.uuid4().hex
    output=r/'diagnostics/review-20261206-binder-ep'/tag
    assert not output.exists()
    native=r/'diagnostics/review-20261206-binder-ep/native/libguestboot.so'
    before=(native.stat().st_size,native.stat().st_mtime_ns) if native.exists() else None
    p=subprocess.run([sys.executable,r/'tools/run_boot_diagnostic.py',tag,'--java-stacks'],cwd=r,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,timeout=5)
    assert p.returncode!=0 and 'fixture already owned; no changes made.' in p.stdout,p.stdout
    assert not output.exists()
    after=(native.stat().st_size,native.stat().st_mtime_ns) if native.exists() else None
    assert before==after,'diagnostic compiled before refusing ownership'
    print('PASS: canonical root ownership blocks development diagnostic before fixture creation, compile or spawn; locks unchanged')
finally:
    if owned:fcntl.flock(lock.fileno(),fcntl.LOCK_UN)
    lock.close()
