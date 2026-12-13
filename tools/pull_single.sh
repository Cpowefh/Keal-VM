#!/bin/bash
PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# 单连接完整下载（CDN 不支持 Range，必须一次下完）
set -uo pipefail
REG="https://docker.1ms.run"
DIGEST="sha256:698f1d07c642a52dec5d3367772fc438cbefdd253b2442da74d653dc135fefbc"
OUT="${PROJECT_ROOT}/redroid15/rootfs.tar.gz"
TOKEN=$(curl -sS --max-time 20 "$REG/openapi/v1/auth/token?service=docker.1ms.run&scope=repository:redroid/redroid:pull" \
  | python3 -c 'import sys,json;d=json.load(sys.stdin);print(d.get("token",d.get("access_token","")))')
[ -z "$TOKEN" ] && { echo "no token"; exit 1; }
echo "token ok (${#TOKEN})"
# 获取 CDN 直链
LOC=$(curl -sS -D - --max-time 15 -H "Authorization: Bearer $TOKEN" \
  "$REG/v2/redroid/redroid/blobs/$DIGEST" -o /dev/null 2>/dev/null \
  | grep -i '^location:' | sed 's/^location: //I' | tr -d '\r')
echo "CDN url obtained (${#LOC} chars)"
# 直连 CDN 全量下载，20 分钟超时
echo "downloading 693 MB..."
curl -sS -L --max-time 1200 "$LOC" -o "$OUT" \
  -w "http=%{http_code} size=%{size_download} speed=%{speed_download} time=%{time_total}\n"
echo "size=$(stat -c %s "$OUT")"
sha256sum "$OUT"
echo "expected: 698f1d07c642a52dec5d3367772fc438cbefdd253b2442da74d653dc135fefbc"
