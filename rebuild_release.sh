#!/usr/bin/env bash
set -Eeuo pipefail

PROJECT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
SERVICE=pitrix.service
TARGET=/usr/local/bin/pitrix
BACKUP=
STAGED=
BACKUP_VALID=0
DEPLOY_STARTED=0
# 使用已装有 SCons 的解释器，不下载依赖。也可指定已准备好的 uv 环境解释器。
UV_RUN=(uv run --offline --no-python-downloads --no-project --python "${SCONS_PYTHON:-/usr/bin/python3}" python -I)

log() {
  printf '[pitrix-release] %s\n' "$*"
}

wait_ready() {
  local attempt stable=0
  for ((attempt=0; attempt<60; attempt++)); do
    if systemctl is-active --quiet "$SERVICE" &&
       curl --fail --silent --max-time 2 http://127.0.0.1:8000/api/health | grep -q '"ready":true'; then
      stable=$((stable + 1))
      if [[ $stable -ge 4 ]]; then return 0; fi
    else
      stable=0
    fi
    sleep 0.5
  done
  systemctl status "$SERVICE" --no-pager -l || true
  journalctl -u "$SERVICE" -n 50 --no-pager || true
  return 1
}

# GNU sync FILE 对该文件执行 fsync。临时文件与目标在同一目录，不跨文件系统。
# 上线、回退共用 file sync -> rename -> directory sync；备份也先持久化再停服务。
persist_file() {
  local src=$1 dir_path=${1%/*}
  sync -- "$src"
  if [[ $# -eq 2 ]]; then
    [[ ${2%/*} == "$dir_path" ]] || { log 'Staging and target directories differ'; return 1; }
    mv -fT -- "$src" "$2"
  fi
  sync -- "$dir_path"
}

stage_binary() {
  STAGED=$(mktemp "${TARGET}.new.XXXXXXXX")
  install -o root -g root -m 0755 -- "$1" "$STAGED"
  cmp -s -- "$1" "$STAGED"
}

cleanup() {
  if [[ -n "$STAGED" ]]; then rm -f -- "$STAGED"; fi
  if [[ -n "$BACKUP" && $BACKUP_VALID -eq 0 ]]; then rm -f -- "$BACKUP"; fi
}

rollback() {
  local status=$1
  trap - ERR
  trap '' INT TERM
  log "Deployment failed with status ${status}"
  if [[ $DEPLOY_STARTED -eq 1 ]]; then
    log "Stopping failed release and restoring ${BACKUP}; retain this backup for manual recovery"
    systemctl stop "$SERVICE"
    if [[ -n "$STAGED" ]]; then rm -f -- "$STAGED"; fi
    stage_binary "$BACKUP"
    persist_file "$STAGED" "$TARGET"
    STAGED=
    cmp -s -- "$BACKUP" "$TARGET"
    systemctl start "$SERVICE"
    wait_ready
    log "Rollback verified"
  fi
  exit "$status"
}

lock_release() {
  # 不创建共享临时锁文件；并发运行本脚本时不可同时替换同一目录里的二进制。
  exec 9<"${TARGET%/*}"
  flock -n 9 || { log 'Another release holds the deployment lock'; return 1; }
}

release() {
  local required_command src_hash dst_hash ldd_output artifact scons_entry
  local -a required=(file ldd install systemctl journalctl curl sha256sum grep cmp mktemp flock sync mv)
  if [[ $# -eq 0 ]]; then
    artifact="$PROJECT_DIR/pitrix"
    required+=(uv gcc scons)
  elif [[ $# -eq 2 && $1 == --from-build && -n $2 ]]; then
    artifact=$2
    if [[ $artifact != /* ]]; then artifact="$PWD/$artifact"; fi
    [[ -f $artifact && ! -L $artifact ]] || { log 'Expected a regular prebuilt ARM binary'; exit 1; }
  else
    log "Usage: $0 [--from-build <trusted ARM binary>]"
    exit 2
  fi
  for required_command in "${required[@]}"; do
    command -v "$required_command" >/dev/null || { log "Missing required command: ${required_command}"; exit 1; }
  done
  for required_command in sync mv; do
    if ! LC_ALL=C "$required_command" --version | grep -F 'GNU coreutils' >/dev/null; then
      log "GNU coreutils ${required_command} required"; exit 1
    fi
  done
  lock_release
  trap cleanup EXIT
  trap 'rollback $?' ERR
  trap 'rollback 130' INT
  trap 'rollback 143' TERM

  cd "$PROJECT_DIR"
  if [[ $# -eq 0 ]]; then
    # 运行发行版 SCons 包装脚本，让旧 Debian SCons 自行定位 /usr/lib/scons 等目录。
    scons_entry=$(type -P scons)
    log 'Preflight build (offline SCons via uv)'
    "${UV_RUN[@]}" "$scons_entry" -n
    log 'Building PiTrix'
    "${UV_RUN[@]}" "$scons_entry"
  else
    log "Using trusted prebuilt artifact: ${artifact}"
  fi
  # 只检查即将发布的快照；候选源在校验后发生变化会在最终 SHA-256 对比时回退。
  stage_binary "$artifact"
  file -- "$STAGED" | grep -Eq 'ELF 32-bit LSB (pie )?executable, ARM'
  ldd_output=$(LC_ALL=C ldd "$STAGED" 2>&1)
  printf '%s\n' "$ldd_output"
  if grep -q 'not found' <<<"$ldd_output"; then
    log 'A runtime dependency is missing'
    exit 1
  fi
  if [[ ! -f "$TARGET" || -L "$TARGET" ]]; then
    log "Refusing deployment: ${TARGET} is not a regular rollback source"
    exit 1
  fi
  BACKUP=$(mktemp "${TARGET}.backup-$(date +%Y%m%d-%H%M%S).XXXXXXXX")
  cp -p -- "$TARGET" "$BACKUP"
  cmp -s -- "$TARGET" "$BACKUP"
  persist_file "$BACKUP"
  BACKUP_VALID=1
  log "Backup created: ${BACKUP}"

  DEPLOY_STARTED=1
  log "Stopping ${SERVICE}"
  systemctl stop "$SERVICE"
  persist_file "$STAGED" "$TARGET"
  STAGED=
  systemctl start "$SERVICE"
  wait_ready

  src_hash=$(sha256sum -- "$artifact")
  dst_hash=$(sha256sum -- "$TARGET")
  [[ ${src_hash%% *} == "${dst_hash%% *}" ]]
  trap - ERR INT TERM
  log "Deployment succeeded: ${dst_hash%% *}"
  log "Rollback binary retained at: ${BACKUP}"
}

if [[ ${BASH_SOURCE[0]} == "$0" ]]; then release "$@"; fi
