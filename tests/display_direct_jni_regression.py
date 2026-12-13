#!/usr/bin/env python3
from pathlib import Path
import subprocess
R=Path(__file__).resolve().parents[1];D=R/'diagnostics/review-20261212-v51-graphics';CC=R/'.toolchain/android-sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/linux-arm64/bin/aarch64-linux-android35-clang'
D.mkdir(parents=True,exist_ok=True)
HOST=D/'libkeal_vm_native_host.a'
subprocess.run(['bash',str(R/'scripts/build_rust_native.sh'),'host',str(HOST)],check=True,cwd=R)
subprocess.run([str(CC),'-O2','-Wall','-Wextra','-pthread','-fPIC','-shared','-Wl,--gc-sections','-Wl,--exclude-libs,ALL','-Wl,--no-undefined',str(R/'tests/display_direct_jni_fixture.c'),str(HOST),'-o',str(D/'libdisplaydirectjnitest.so')],check=True,cwd=R)
classes=D/'direct-jni-classes';classes.mkdir(exist_ok=True)
subprocess.run(['javac','-d',str(classes),str(R/'tests/DisplayDirectJniTest.java')],check=True,cwd=R)
subprocess.run(['java','-cp',str(classes),'keal.vm.DisplayDirectJniTest',str(D/'libdisplaydirectjnitest.so')],check=True,cwd=R,timeout=60)
