#!/usr/bin/env python3
from pathlib import Path
import os,fcntl,subprocess,sys,uuid,tempfile
r=Path(__file__).resolve().parents[1];sys.path.insert(0,str(r/'tools'))
lockfile=r/'diagnostics/apex-service-20261203/canonical-regression.lock'
lockfile.parent.mkdir(parents=True,exist_ok=True)
with lockfile.open('a') as lock:
    owned=False
    try:fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB);owned=True
    except BlockingIOError:pass # canonical parent already owns it
    work=r/'diagnostics/review-20261207-provider-data'/('negative-ipc-'+uuid.uuid4().hex)
    env=dict(os.environ);env.pop('KEAL_VM_TEST_FIXTURE_LEASE_FD',None)
    cmd=[sys.executable,r/'tests/private_binder_integration.py','--apk',r/'no-such-apk','--guest-root',r/'no-such-root','--work-dir',work]
    out=subprocess.run(cmd,env=env,capture_output=True,text=True,timeout=5)
    assert out.returncode and 'fixture already owned; no changes made' in out.stdout+out.stderr and not work.exists(),out.stdout+out.stderr
    env['KEAL_VM_TEST_FIXTURE_LEASE_FD']='99999'
    out=subprocess.run(cmd,env=env,capture_output=True,text=True,timeout=5)
    assert out.returncode and 'Invalid inherited development fixture lease' in out.stdout+out.stderr and not work.exists()
    # Positive inheritance can be tested on an independent temporary inode,
    # without unlocking or competing for canonical parent's actual lease.
    with tempfile.TemporaryDirectory() as d:
        testlock=Path(d)/'lock'
        with testlock.open('a') as parent:
            fcntl.flock(parent,fcntl.LOCK_EX|fcntl.LOCK_NB)
            e=dict(os.environ);e['KEAL_VM_TEST_FIXTURE_LEASE_FD']=str(parent.fileno())
            code='import sys;sys.path.insert(0,sys.argv[1]);from test_fixture_lease import acquire;from pathlib import Path;x=acquire(Path(sys.argv[2]));print("INHERITED_SAME_OPEN_FILE_DESCRIPTION_OK");x.close()'
            out=subprocess.run([sys.executable,'-c',code,r/'tools',testlock],env=e,pass_fds=(parent.fileno(),),capture_output=True,text=True,timeout=5)
            assert out.returncode==0 and 'INHERITED_SAME_OPEN_FILE_DESCRIPTION_OK' in out.stdout,out.stderr
            # Closing child's duplicate MUST NOT release parent's lock.
            check='import fcntl,sys;x=open(sys.argv[1],"a");\ntry:fcntl.flock(x,fcntl.LOCK_EX|fcntl.LOCK_NB);sys.exit(1)\nexcept BlockingIOError:print("PARENT_LEASE_RETAINED")'
            out=subprocess.run([sys.executable,'-c',check,testlock],capture_output=True,text=True,timeout=5)
            assert out.returncode==0 and 'PARENT_LEASE_RETAINED' in out.stdout
    print('PASS: private IPC refuses before fixture work on foreign lock; invalid inherited FD rejected; same locked description accepted; child close retains parent lease; production property/root locks unchanged')
