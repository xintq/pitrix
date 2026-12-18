#!/usr/bin/env bash
# 仅操作独占临时目录。systemctl/curl/构建/所有者均为 mock；真实验证 rename/fsync。
set -Eeuo pipefail
src_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
root_dir=$(mktemp -d)
trap 'rm -rf -- "$root_dir"' EXIT

run_case() (
  source "$src_dir/rebuild_release.sh"
  local scenario=$1 dir_path="$root_dir/$1"
  mkdir -p "$dir_path/bin" "$dir_path/src"
  PROJECT_DIR="$dir_path/src"
  TARGET="$dir_path/bin/pitrix"
  SERVICE=mock-pitrix.service
  printf old > "$TARGET"
  printf new > "$PROJECT_DIR/pitrix"
  printf new > "$dir_path/candidate build"
  mkdir "$dir_path/tool-bin"
  printf '%s\n' '#!/usr/bin/env bash' 'exit 1' > "$dir_path/tool-bin/scons"
  chmod +x "$dir_path/tool-bin/scons"
  export PATH="$dir_path/tool-bin:$PATH"
  # 保留旧 inode 的硬链接；原地覆盖将导致这些观察点内容变化。
  ln "$TARGET" "$dir_path/old.inode"
  local builds=0
  flock() { :; }
  uv() {
    [[ $scenario == success && "${@: -1}" == -n || $scenario == success && "${@: -1}" == */scons ]]
    builds=$((builds + 1))
  }
  sync() {
    if [[ $1 != --version ]]; then printf 'sync:%s\n' "${@: -1}" >> "$root_dir/$scenario/events"; fi
    command sync "$@"
  }
  mv() {
    if [[ $1 != --version ]]; then printf 'rename:%s:%s\n' "${@: -2:1}" "${@: -1}" >> "$root_dir/$scenario/events"; fi
    command mv "$@"
  }
  gcc() { return 1; }
  file() { printf '%s\n' 'pitrix: ELF 32-bit LSB executable, ARM'; }
  ldd() { printf '%s\n' 'linked dependencies'; }
  install() { cp -- "${@: -2:1}" "${@: -1}"; }
  journalctl() { :; }
  sleep() { :; }
  systemctl() {
    if [[ $1 == start && $(< "$TARGET") == new ]]; then
      ln "$TARGET" "$dir_path/new.inode"
    fi
    return 0
  }
  curl() {
    [[ $scenario != rollback || $(< "$TARGET") == old ]] || return 1
    printf '%s' '{"ready":true}'
  }
  if [[ $scenario == success ]]; then
    release
    [[ $builds -eq 2 ]]
  else
    release --from-build "$dir_path/candidate build"
    [[ $builds -eq 0 ]]
  fi
)

for scenario in success prebuilt rollback; do
  set +e
  (set -e; run_case "$scenario")
  status=$?
  set -e
  dir_path="$root_dir/$scenario"
  if [[ $scenario != rollback ]]; then
    [[ $status -eq 0 && $(< "$dir_path/bin/pitrix") == new ]]
  else
    [[ $status -ne 0 && $(< "$dir_path/bin/pitrix") == old ]]
  fi
  backups=("$dir_path/bin/"pitrix.backup-*)
  [[ ${#backups[@]} -eq 1 && -f ${backups[0]} && $(< "${backups[0]}") == old ]]
  [[ $(< "$dir_path/old.inode") == old && $(< "$dir_path/new.inode") == new ]]
  [[ ! "$dir_path/bin/pitrix" -ef "${backups[0]}" ]]
  events=()
  while IFS= read -r line; do events+=("$line"); done < "$dir_path/events"
  [[ ${events[0]} == "sync:${backups[0]}" && ${events[1]} == "sync:$dir_path/bin" ]]
  expected=5; if [[ $scenario == rollback ]]; then expected=8; fi
  [[ ${#events[@]} -eq $expected ]]
  for ((i=2; i<expected; i+=3)); do
    stage=${events[i]#sync:}
    [[ $stage == "$dir_path/bin/pitrix.new."* && ${events[i+1]} == "rename:$stage:$dir_path/bin/pitrix" && ${events[i+2]} == "sync:$dir_path/bin" ]]
  done
  shopt -s nullglob
  stages=("$dir_path/bin/"pitrix.new.*)
  [[ ${#stages[@]} -eq 0 ]]
done
printf '%s\n' '临时目录发布与健康失败回退测试通过'
