"""Development fixture serialization only; no production lock relaxation.
Canonical parent may explicitly pass the same locked open-file description.
Children close (never LOCK_UN) their inherited duplicate so parent retains lease.
"""
import fcntl,os
from pathlib import Path

def acquire(lockfile: Path):
    inherited=os.environ.get('KEAL_VM_TEST_FIXTURE_LEASE_FD')
    if inherited is not None:
        try:
            fd=int(inherited)
            if fd<3:raise ValueError('standard fd not a fixture lease')
            actual=os.fstat(fd);expected=os.stat(lockfile)
            if (actual.st_dev,actual.st_ino)!=(expected.st_dev,expected.st_ino):raise ValueError('foreign fixture lease inode')
            fcntl.flock(fd,fcntl.LOCK_EX|fcntl.LOCK_NB)
            return os.fdopen(os.dup(fd),'a')
        except (OSError,ValueError) as error:raise SystemExit('Invalid inherited development fixture lease; no changes made: '+str(error))
    lockfile.parent.mkdir(parents=True,exist_ok=True)
    lease=lockfile.open('a')
    try:fcntl.flock(lease.fileno(),fcntl.LOCK_EX|fcntl.LOCK_NB)
    except BlockingIOError:
        lease.close()
        raise SystemExit('Canonical/development guest-root fixture already owned; no changes made.')
    return lease
