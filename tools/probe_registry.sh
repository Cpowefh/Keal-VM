#!/bin/bash
# 探测各 Docker 镜像源：manifest 可达性、token 机制、blob Range 支持、速度
DIGEST="sha256:698f1d07c642a52dec5d3367772fc438cbefdd253b2442da74d653dc135fefbc"
REPOS=(
  "https://docker.1ms.run|docker.1ms.run|openapi/v1/auth/token"
  "https://docker.m.daocloud.io|docker.m.daocloud.io|auth/token"
  "https://docker.aityp.com|docker.aityp.com|"
  "https://docker.xuanyuan.me|docker.xuanyuan.me|"
  "https://hub.rat.dev|hub.rat.dev|"
  "https://docker.1panel.live|docker.1panel.live|"
  "https://dockerpull.org|dockerpull.org|"
  "https://docker.unsee.tech|docker.unsee.tech|"
  "https://docker.udayun.com|docker.udayun.com|"
  "https://docker.m.daocloud.io|docker.m.daocloud.io|auth/token"
  "https://registry.dockermirror.com|registry.dockermirror.com|"
  "https://docker. keeperli.com|docker.keeperli.com|"
)
for spec in "${REPOS[@]}"; do
  IFS='|' read -r REG SVC AUTHPATH <<< "$spec"
  REG=$(echo "$REG" | tr -d ' ')
  SVC=$(echo "$SVC" | tr -d ' ')
  printf "%-38s " "$REG"
  # 1) 检查 manifest 401 challenge
  CH=$(curl -sS -I --max-time 8 "$REG/v2/redroid/redroid/manifests/15.0.0_64only-latest" 2>/dev/null | grep -i '^www-authenticate:' | head -1)
  echo -n "challenge=${CH:0:45} "
  # 2) 尝试拿 token
  TOKEN=""
  if echo "$CH" | grep -qi 'bearer'; then
    REALM=$(echo "$CH" | sed -n 's/.*realm="\([^"]*\)".*/\1/pI' | tr -d '\r')
    TOKEN=$(curl -sS --max-time 8 "$REALM?service=$SVC&scope=repository:redroid/redroid:pull" 2>/dev/null | python3 -c 'import sys,json;d=json.load(sys.stdin);print(d.get("token",d.get("access_token","")))' 2>/dev/null)
  fi
  echo -n "token=${#TOKEN} "
  # 3) blob 请求：拿 Location 并直接测 Range（2MB）
  HDR=$(curl -sS -D - --max-time 8 -H "Authorization: Bearer $TOKEN" \
    "$REG/v2/redroid/redroid/blobs/$DIGEST" -o /dev/null 2>/dev/null)
  LOC=$(echo "$HDR" | grep -i '^location:' | sed 's/^location: //I' | tr -d '\r')
  CODE=$(echo "$HDR" | grep -oE 'HTTP/[0-9.]+ [0-9]+' | tail -1 | awk '{print $2}')
  echo -n "blob=$CODE "
  URL="$LOC"; [ -z "$URL" ] && URL="$REG/v2/redroid/redroid/blobs/$DIGEST"
  if [ -n "$URL" ]; then
    R=$(curl -sS -L --max-time 12 -H "Authorization: Bearer $TOKEN" -H "Range: bytes=100000000-101999999" \
      "$URL" -o /dev/null -w "%{http_code}:%{size_download}:%{speed_download}" 2>/dev/null)
    echo "range=$R"
  else
    echo "range=n/a"
  fi
done
