#!/usr/bin/env python3
from pathlib import Path
import subprocess
R=Path(__file__).resolve().parents[1];D=R/'diagnostics/review-20261212-v51-graphics';classes=D/'direct-jni-classes'
# Builds/runs the production-code JNI lifetime regression BEFORE the benchmark.
subprocess.run(['python',str(R/'tests/display_direct_jni_regression.py')],check=True,cwd=R)
subprocess.run(['javac','-classpath',str(classes),'-d',str(classes),str(R/'tests/DisplayDirectJniBench.java')],check=True,cwd=R)
subprocess.run(['java','-cp',str(classes),'keal.vm.DisplayDirectJniBench',str(D/'libdisplaydirectjnitest.so')],check=True,cwd=R,timeout=90)
