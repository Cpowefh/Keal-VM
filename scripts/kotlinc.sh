#!/data/data/com.termux/files/usr/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
K="$ROOT/.toolchain/kotlin-2.1.20"
[ -f "$K/kotlin-compiler-embeddable-2.1.20.jar" ] || { echo 'Run python scripts/setup_kotlin.py first' >&2; exit 1; }
# Compiler runs on its pinned 2.1 stdlib; app/test classpaths explicitly use
# stdlib 2.0.21 and metadata 2.0 for installed build-tools 35 D8 compatibility.
CP=""
for jar in "$K"/*.jar; do
 [ "${jar##*/}" = kotlin-stdlib-2.0.21.jar ] && continue
 CP="${CP:+$CP:}$jar"
done
# Offline build: no mutable network/compiler auto-update.
exec java -Djansi.mode=strip -Dkotlin.colors.enabled=false -cp "$CP" org.jetbrains.kotlin.cli.jvm.K2JVMCompiler -no-stdlib -no-reflect -language-version 2.0 -api-version 2.0 -Xmetadata-version=2.0.0 "$@"
