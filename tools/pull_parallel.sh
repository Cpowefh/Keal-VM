#!/bin/bash
PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# 并行分段下载 Redroid layer，用 curl（已验证 curl 的 Range 有效）
set -uo pipefail
REG="https://docker.1ms.run"
DIGEST="sha256:698f1d07c642a52dec5d3367772fc438cbefdd253b2442da74d653dc135fefbc"
TOTAL=693612895
N=8
OUT="${PROJECT_ROOT}/redroid15/rootfs.tar.gz"
PARTS="${PROJECT_ROOT}/redroid15/parts"
mkdir -p "$PARTS"

TOKEN=$(curl -sS --max-time 20 "$REG/openapi/v1/auth/token?service=docker.1ms.run&scope=repository:redroid/redroid:pull" \
  | python3 -c 'import sys,json;d=json.load(sys.stdin);print(d.get("token",d.get("access_token","")))')
[ -z "$TOKEN" ] && { echo "no token"; exit 1; }
echo "token ok (${#TOKEN})"

CHUNK=$((TOTAL / N))
pids=()
for i in $(seq 0 $((N-1))); do
  START=$((i * CHUNK))
  if [ $i -eq $((N-1)) ]; then END=$((TOTAL - 1)); else END=$((START + CHUNK - 1)); fi
  PF="$PARTS/part.$(printf %02d $i)"
  HAVE=0; [ -f "$PF" ] && HAVE=$(stat -c %s "$PF")
  WANT=$((END - START + 1))
  if [ "$HAVE" -ge "$WANT" ]; then echo "part $i complete"; continue; fi
  (
    curl -sS --max-time 2400 -H "Authorization: Bearer $TOKEN" \
      -H "Range: bytes=$((START+HAVE))-$END" \
      -o "$PF" "$REG/v2/redroid/redroid/blobs/$DIGEST" 2>/dev/null
  ) &
  pids+=($!)
  echo "started part $i ($START-$END)"
done

echo "waiting..."
for p in "${pids[@]}"; do wait "$p"; done

echo "=== part sizes ==="
ls -l "$PARTS" | tail -n +2
echo "=== assembling ==="
: > "$OUT"
for i in $(seq 0 $((N-1))); do
  cat "$PARTS/part.$(printf %02d $i)" >> "$OUT"
done
echo "size=$(stat -c %s "$OUT") expected=$TOTAL"
sha256sum "$OUT"
echo "expected sha: 698f1d07c642a52dec5d3367772fc438cbefdd253b2442da74d653dc135fefbc"
