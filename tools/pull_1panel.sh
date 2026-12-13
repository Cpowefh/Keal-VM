#!/bin/bash
PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# 从 docker.1panel.live 多线程下载 Redroid 15 layer
# 关键：curl 直接写正式 part 文件，用 -C - 断点续传（不使用临时文件覆盖）
set -uo pipefail
REG="https://docker.1panel.live"
DIGEST="sha256:698f1d07c642a52dec5d3367772fc438cbefdd253b2442da74d653dc135fefbc"
TOTAL=693612895
N=${N:-32}
OUT="${PROJECT_ROOT}/redroid15/rootfs.tar.gz"
PARTS="${PROJECT_ROOT}/redroid15/parts1panel"
mkdir -p "$PARTS"

CHUNK=$(( (TOTAL + N - 1) / N ))
pids=()
for i in $(seq 0 $((N-1))); do
  START=$((i * CHUNK))
  END=$((START + CHUNK - 1)); [ $END -ge $TOTAL ] && END=$((TOTAL-1))
  [ $START -ge $TOTAL ] && break
  PF="$PARTS/part.$(printf %03d $i)"
  WANT=$((END - START + 1))
  HAVE=0; [ -f "$PF" ] && HAVE=$(stat -c %s "$PF")
  if [ "$HAVE" -ge "$WANT" ]; then echo "part $i complete ($WANT)"; continue; fi
  (
    # curl -C - 从已有偏移续传，直接写入正式 part（不会覆盖已完成数据）
    for attempt in 1 2 3 4 5 6 7 8 9 10; do
      HAVE=$(stat -c %s "$PF" 2>/dev/null || echo 0)
      [ "$HAVE" -ge "$WANT" ] && break
      # 限定本次请求区间：从 HAVE 到 END
      curl -sS --max-time 120 -H "Range: bytes=$((START+HAVE))-$END" \
        "$REG/v2/redroid/redroid/blobs/$DIGEST" >> "$PF" 2>/dev/null
      sleep 1
    done
  ) &
  pids+=($!)
done
echo "started ${#pids[@]} download threads"

# 进度监控
while true; do
  ALIVE=0
  for p in "${pids[@]}"; do kill -0 "$p" 2>/dev/null && ALIVE=$((ALIVE+1)); done
  SZ=$(find "$PARTS" -name 'part.[0-9]*' ! -name '*.tmp' -exec cat {} + 2>/dev/null | wc -c)
  echo "progress: $((SZ/1048576)) / $((TOTAL/1048576)) MB (alive=$ALIVE)"
  [ "$ALIVE" -eq 0 ] && break
  sleep 20
done
for p in "${pids[@]}"; do wait "$p"; done

echo "=== assembling ==="
: > "$OUT"
for i in $(seq 0 $((N-1))); do
  PF="$PARTS/part.$(printf %03d $i)"
  [ -f "$PF" ] && cat "$PF" >> "$OUT"
done
SZ=$(stat -c %s "$OUT")
echo "size=$SZ expected=$TOTAL"
if [ "$SZ" -eq "$TOTAL" ]; then
  echo "sha256=$(sha256sum "$OUT" | cut -d' ' -f1)"
  echo "expected=698f1d07c642a52dec5d3367772fc438cbefdd253b2442da74d653dc135fefbc"
fi
