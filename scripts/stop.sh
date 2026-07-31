#!/usr/bin/env bash
# 停止并清理 wow60 本地 realmd / mangosd 进程。
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
START_SCRIPT="${ROOT}/scripts/start.sh"

usage() {
  cat <<EOF
用法：
  $0            停止并清理 realmd/mangosd
  $0 --status   查看 realmd/mangosd 状态
  $0 -h|--help  显示帮助
EOF
}

if [[ ! -x "$START_SCRIPT" ]]; then
  echo "找不到可执行启动脚本: $START_SCRIPT" >&2
  exit 1
fi

case "${1:-}" in
  "")
    exec "$START_SCRIPT" --stop
    ;;
  --status)
    exec "$START_SCRIPT" --status
    ;;
  -h|--help)
    usage
    ;;
  *)
    echo "未知参数: $1" >&2
    usage >&2
    exit 1
    ;;
esac
