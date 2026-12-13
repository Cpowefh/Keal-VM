#!/usr/bin/env python3
from pathlib import Path
import json,subprocess
R=Path(__file__).resolve().parents[1];D=R/'diagnostics/review-20261212-v51-graphics/graphics-policy-classes';D.mkdir(parents=True,exist_ok=True)
K=R/'.toolchain/kotlin-2.1.20/kotlin-stdlib-2.0.21.jar'
subprocess.run(['bash',str(R/'scripts/kotlinc.sh'),'-jvm-target','21','-classpath',str(K),'-d',str(D),str(R/'host-app/src/main/java/keal/vm/GraphicsPayloadPolicy.kt'),str(R/'tests/GraphicsPayloadPolicyTest.kt')],check=True,cwd=R)
manifest=json.loads((R/'host-app/src/main/assets/graphics-manifest.json').read_text());paths=[x['path'] for x in manifest['files']]
assert len(set(paths))==len(paths)
subprocess.run(['java','-cp',str(D)+':'+str(K),'keal.vm.GraphicsPayloadPolicyTest',*paths],check=True,cwd=R)
