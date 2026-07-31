#!/usr/bin/env bash
set -Eeuo pipefail

# 从当前测试数据库生成一份清洗后的基础库包。
# 脚本只读取源库；会在同一 MySQL 实例上创建临时库用于清洗 realmd/characters，
# 完成后删除临时库。不要把真实账号、角色、IP 或密码写入导出包。

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

MANGOSD_CONF="${MANGOSD_CONF:-$REPO_ROOT/run/config/mangosd.conf}"
BASELINE_VERSION="${BASELINE_VERSION:-$(date +%Y%m%d%H%M)}"
OUTPUT_ROOT="${OUTPUT_ROOT:-$REPO_ROOT/output/db-baselines}"
REALM_NAME="${REALM_NAME:-Titan Local Dev}"
REALM_ADDRESS="${REALM_ADDRESS:-127.0.0.1}"
REALM_LOCAL_ADDRESS="${REALM_LOCAL_ADDRESS:-127.0.0.1}"
REALM_LOCAL_SUBNET="${REALM_LOCAL_SUBNET:-255.255.255.0}"
KEEP_TEMP_DATABASES="${KEEP_TEMP_DATABASES:-0}"

TEMP_DIR=""
LOGIN_CNF=""
WORLD_CNF=""
CHAR_CNF=""
TEMP_REALMD_DB=""
TEMP_CHAR_DB=""
TEMP_REALMD_CREATED=0
TEMP_CHAR_CREATED=0
CLEANUP_ENABLED=0

cleanup() {
  local status="$?"
  set +e

  if [[ "${KEEP_TEMP_DATABASES:-0}" != "1" ]]; then
    if [[ "${TEMP_REALMD_CREATED:-0}" == "1" && -n "${LOGIN_CNF:-}" && -f "$LOGIN_CNF" && -n "${TEMP_REALMD_DB:-}" ]]; then
      mysql_exec "$LOGIN_CNF" "DROP DATABASE IF EXISTS $(sql_ident "$TEMP_REALMD_DB")" >/dev/null 2>&1
    fi

    if [[ "${TEMP_CHAR_CREATED:-0}" == "1" && -n "${CHAR_CNF:-}" && -f "$CHAR_CNF" && -n "${TEMP_CHAR_DB:-}" ]]; then
      mysql_exec "$CHAR_CNF" "DROP DATABASE IF EXISTS $(sql_ident "$TEMP_CHAR_DB")" >/dev/null 2>&1
    fi
  fi

  if [[ "${CLEANUP_ENABLED:-0}" == "1" ]]; then
    if [[ -n "${LOGIN_CNF:-}" && -f "$LOGIN_CNF" ]]; then rm "$LOGIN_CNF"; fi
    if [[ -n "${WORLD_CNF:-}" && -f "$WORLD_CNF" ]]; then rm "$WORLD_CNF"; fi
    if [[ -n "${CHAR_CNF:-}" && -f "$CHAR_CNF" ]]; then rm "$CHAR_CNF"; fi
    if [[ -n "${TEMP_DIR:-}" && -d "$TEMP_DIR" ]]; then rmdir "$TEMP_DIR" 2>/dev/null || true; fi
  fi

  exit "$status"
}

need_cmd() {
  if ! command -v "$1" >/dev/null 2>&1; then
    echo "缺少命令：$1" >&2
    exit 1
  fi
}

read_db_info() {
  local key="$1"
  local file="$2"
  local value

  value="$(awk -F '"' -v key="$key" '$0 ~ "^[[:space:]]*" key "[[:space:]]*=" { print $2; exit }' "$file")"
  if [[ -z "$value" ]]; then
    echo "未在配置中找到 $key：$file" >&2
    exit 1
  fi

  printf '%s' "$value"
}

split_db_info() {
  local info="$1"
  local prefix="$2"
  local host port user password database

  IFS=';' read -r host port user password database <<< "$info"
  if [[ -z "$host" || -z "$port" || -z "$user" || -z "$database" ]]; then
    echo "数据库配置格式不完整：$prefix" >&2
    exit 1
  fi

  printf -v "${prefix}_HOST" '%s' "$host"
  printf -v "${prefix}_PORT" '%s' "$port"
  printf -v "${prefix}_USER" '%s' "$user"
  printf -v "${prefix}_PASSWORD" '%s' "$password"
  printf -v "${prefix}_DATABASE" '%s' "$database"
}

write_client_cnf() {
  local path="$1"
  local host="$2"
  local port="$3"
  local user="$4"
  local password="$5"

  umask 077
  {
    printf '[client]\n'
    printf 'host=%s\n' "$host"
    printf 'port=%s\n' "$port"
    printf 'user=%s\n' "$user"
    printf 'password=%s\n' "$password"
    printf 'default-character-set=utf8\n'
  } > "$path"
}

sql_ident() {
  local value="${1//\`/\`\`}"
  printf '`%s`' "$value"
}

sql_string() {
  local value="${1//\\/\\\\}"
  value="${value//\'/\\\'}"
  printf "'%s'" "$value"
}

mysql_exec() {
  local cnf="$1"
  local sql="$2"

  mysql --defaults-extra-file="$cnf" --batch --skip-column-names -e "$sql"
}

mysql_exec_db() {
  local cnf="$1"
  local database="$2"
  local sql="$3"

  mysql --defaults-extra-file="$cnf" "$database" -e "$sql"
}

mysqldump_supports() {
  local option="$1"
  mysqldump --help 2>/dev/null | grep -q -- "$option"
}

build_dump_options() {
  DUMP_OPTIONS=(
    --single-transaction
    --quick
    --routines
    --triggers
    --events
    --hex-blob
    --default-character-set=utf8
  )

  if mysqldump_supports '--column-statistics'; then
    DUMP_OPTIONS+=(--column-statistics=0)
  fi

  if mysqldump_supports '--set-gtid-purged'; then
    DUMP_OPTIONS+=(--set-gtid-purged=OFF)
  fi

  if mysqldump_supports '--no-tablespaces'; then
    DUMP_OPTIONS+=(--no-tablespaces)
  fi
}

clone_database() {
  local cnf="$1"
  local source_db="$2"
  local temp_db="$3"

  if [[ "$source_db" == "$temp_db" ]]; then
    echo "临时库名不能等于源库名：$source_db" >&2
    exit 1
  fi

  echo "创建临时库：$temp_db"
  mysql_exec "$cnf" "CREATE DATABASE $(sql_ident "$temp_db") DEFAULT CHARACTER SET utf8 COLLATE utf8_general_ci"
  case "$temp_db" in
    "$TEMP_REALMD_DB")
      TEMP_REALMD_CREATED=1
      ;;
    "$TEMP_CHAR_DB")
      TEMP_CHAR_CREATED=1
      ;;
  esac

  echo "复制源库 $source_db -> $temp_db"
  mysqldump --defaults-extra-file="$cnf" "${DUMP_OPTIONS[@]}" "$source_db" |
    mysql --defaults-extra-file="$cnf" "$temp_db"
}

drop_database() {
  local cnf="$1"
  local database="$2"

  if [[ "$KEEP_TEMP_DATABASES" == "1" ]]; then
    echo "保留临时库：$database"
    return
  fi

  echo "删除临时库：$database"
  mysql_exec "$cnf" "DROP DATABASE $(sql_ident "$database")"
  case "$database" in
    "$TEMP_REALMD_DB")
      TEMP_REALMD_CREATED=0
      ;;
    "$TEMP_CHAR_DB")
      TEMP_CHAR_CREATED=0
      ;;
  esac
}

truncate_existing_tables() {
  local cnf="$1"
  local database="$2"
  shift 2

  local quoted_names=""
  local table
  for table in "$@"; do
    if [[ -n "$quoted_names" ]]; then
      quoted_names+=","
    fi
    quoted_names+="$(sql_string "$table")"
  done

  if [[ -z "$quoted_names" ]]; then
    return
  fi

  local sql
  sql="$(mysql --defaults-extra-file="$cnf" --batch --skip-column-names -e \
    "SELECT CONCAT('TRUNCATE TABLE \`', REPLACE(table_schema, '\`', '\`\`'), '\`.\`', REPLACE(table_name, '\`', '\`\`'), '\`;') FROM information_schema.tables WHERE table_schema = $(sql_string "$database") AND table_name IN ($quoted_names) ORDER BY table_name")"

  if [[ -z "$sql" ]]; then
    return
  fi

  {
    printf 'SET FOREIGN_KEY_CHECKS=0;\n'
    printf '%s\n' "$sql"
    printf 'SET FOREIGN_KEY_CHECKS=1;\n'
  } | mysql --defaults-extra-file="$cnf" "$database"
}

sanitize_realmd() {
  local cnf="$1"
  local database="$2"

  echo "清洗 realmd：清空账号、权限、封禁、角色计数和在线记录"
  truncate_existing_tables "$cnf" "$database" \
    account \
    account_access \
    account_banned \
    ip_banned \
    rbac_account_permissions \
    realmcharacters \
    uptime

  echo "规范 realmlist 为本地默认配置"
  mysql_exec_db "$cnf" "$database" "
    INSERT INTO realmlist
      (id, name, address, localAddress, localSubnetMask, port, icon, realmflags, timezone, allowedSecurityLevel, population, gamebuild_min, gamebuild_max, flag, realmbuilds)
    SELECT
      1,
      $(sql_string "$REALM_NAME"),
      $(sql_string "$REALM_ADDRESS"),
      $(sql_string "$REALM_LOCAL_ADDRESS"),
      $(sql_string "$REALM_LOCAL_SUBNET"),
      8085,
      0,
      0,
      16,
      0,
      0,
      0,
      0,
      2,
      ''
    WHERE NOT EXISTS (SELECT 1 FROM realmlist WHERE id = 1);

    UPDATE realmlist
    SET
      name = $(sql_string "$REALM_NAME"),
      address = $(sql_string "$REALM_ADDRESS"),
      localAddress = $(sql_string "$REALM_LOCAL_ADDRESS"),
      localSubnetMask = $(sql_string "$REALM_LOCAL_SUBNET"),
      population = 0
    WHERE id = 1;

    DELETE FROM realmlist WHERE id <> 1;
  "
}

sanitize_characters() {
  local cnf="$1"
  local database="$2"

  echo "清洗 characters：除 migrations 外全部清空，仅保留结构和迁移记录"
  local sql
  sql="$(mysql --defaults-extra-file="$cnf" --batch --skip-column-names -e \
    "SELECT CONCAT('TRUNCATE TABLE \`', REPLACE(table_schema, '\`', '\`\`'), '\`.\`', REPLACE(table_name, '\`', '\`\`'), '\`;') FROM information_schema.tables WHERE table_schema = $(sql_string "$database") AND table_type = 'BASE TABLE' AND table_name <> 'migrations' ORDER BY table_name")"

  if [[ -z "$sql" ]]; then
    return
  fi

  {
    printf 'SET FOREIGN_KEY_CHECKS=0;\n'
    printf '%s\n' "$sql"
    printf 'SET FOREIGN_KEY_CHECKS=1;\n'
  } | mysql --defaults-extra-file="$cnf" "$database"
}

dump_database_gzip() {
  local cnf="$1"
  local database="$2"
  local output_file="$3"

  echo "导出：$output_file"
  {
    printf -- '-- Titan/WOW60 database baseline\n'
    printf -- '-- Version: %s\n' "$BASELINE_VERSION"
    printf -- '-- Database: %s\n' "$database"
    printf -- '-- Generated at: %s\n\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    mysqldump --defaults-extra-file="$cnf" "${DUMP_OPTIONS[@]}" "$database"
  } | gzip -9c > "$output_file"
}

write_metadata() {
  local output_dir="$1"

  cat > "$output_dir/metadata.json" <<JSON
{
  "name": "titan-db-baseline",
  "version": "$BASELINE_VERSION",
  "generatedAt": "$(date -u +%Y-%m-%dT%H:%M:%SZ)",
  "clientBuild": "5875",
  "realm": {
    "name": "$REALM_NAME",
    "address": "$REALM_ADDRESS",
    "localAddress": "$REALM_LOCAL_ADDRESS",
    "localSubnetMask": "$REALM_LOCAL_SUBNET",
    "port": 8085
  },
  "databases": {
    "realmd": "realmd.sql.gz",
    "characters": "characters.sql.gz",
    "world": "mangos.sql.gz"
  },
  "sanitization": {
    "realmd": "cleared accounts, account access, bans, realm character counts and uptime",
    "characters": "cleared all runtime/player tables except migrations",
    "world": "kept current world data as the playable baseline"
  }
}
JSON
}

write_readme() {
  local output_dir="$1"

  cat > "$output_dir/README.md" <<'README'
# Titan/WOW60 数据库基础包

这是一份清洗后的可运行基础库，不是现场数据库备份。

## 内容

- `db/realmd.sql.gz`：登录库结构、客户端版本、迁移记录和本地默认 realmlist；已清空账号、权限、封禁、角色计数和在线记录。
- `db/characters.sql.gz`：角色库结构和迁移记录；已清空角色、物品、邮件、公会、宠物、拍卖、冷却、复活点、运行状态等数据。
- `db/mangos.sql.gz`：世界库当前可运行基线，包含自定义物品、NPC、任务、掉落、暗黑系统、泰坦碎片商人和迁移记录。
- `metadata.json`：基线版本与清洗说明。
- `checksums.txt`：文件 SHA256 校验。

## 导入示例

```bash
mysql -uroot -p -e "CREATE DATABASE realmd DEFAULT CHARACTER SET utf8 COLLATE utf8_general_ci"
mysql -uroot -p -e "CREATE DATABASE characters DEFAULT CHARACTER SET utf8 COLLATE utf8_general_ci"
mysql -uroot -p -e "CREATE DATABASE mangos DEFAULT CHARACTER SET utf8 COLLATE utf8_general_ci"

gzip -dc db/realmd.sql.gz | mysql -uroot -p realmd
gzip -dc db/characters.sql.gz | mysql -uroot -p characters
gzip -dc db/mangos.sql.gz | mysql -uroot -p mangos
```

导入后按部署环境调整 `run/config/realmd.conf`、`run/config/mangosd.conf` 和 `realmd.realmlist`。生产或公开测试环境不要使用默认密码，也不要把真实 `.env`、数据库密码或玩家数据提交到仓库。

## 配套资源

这份数据库基线需要和同版本客户端补丁配套发布，尤其是 `patch-3.MPQ` 和 `patch-4.MPQ`。DBC 是整表覆盖，`patch-4.MPQ` 中的 DBC 应使用当前最新完整 DBC。
README
}

main() {
  need_cmd mysql
  need_cmd mysqldump
  need_cmd gzip
  need_cmd shasum
  need_cmd tar

  if [[ ! -f "$MANGOSD_CONF" ]]; then
    echo "找不到 mangosd 配置：$MANGOSD_CONF" >&2
    exit 1
  fi

  split_db_info "$(read_db_info 'LoginDatabase.Info' "$MANGOSD_CONF")" LOGIN
  split_db_info "$(read_db_info 'WorldDatabase.Info' "$MANGOSD_CONF")" WORLD
  split_db_info "$(read_db_info 'CharacterDatabase.Info' "$MANGOSD_CONF")" CHAR

  local safe_version
  safe_version="$(printf '%s' "$BASELINE_VERSION" | tr -c '[:alnum:]_-' '_')"

  local output_dir="$OUTPUT_ROOT/titan-db-baseline-$safe_version"
  local db_dir="$output_dir/db"
  local archive="$OUTPUT_ROOT/titan-db-baseline-$safe_version.tar.gz"
  if [[ -e "$output_dir" || -e "$archive" ]]; then
    echo "输出已存在，请换一个 BASELINE_VERSION：$safe_version" >&2
    exit 1
  fi

  local temp_suffix
  temp_suffix="$(date +%Y%m%d%H%M%S)_$$"
  TEMP_REALMD_DB="titan_base_${temp_suffix}_realmd"
  TEMP_CHAR_DB="titan_base_${temp_suffix}_chars"

  TEMP_DIR="$(mktemp -d)"
  LOGIN_CNF="$TEMP_DIR/login.cnf"
  WORLD_CNF="$TEMP_DIR/world.cnf"
  CHAR_CNF="$TEMP_DIR/characters.cnf"
  write_client_cnf "$LOGIN_CNF" "$LOGIN_HOST" "$LOGIN_PORT" "$LOGIN_USER" "$LOGIN_PASSWORD"
  write_client_cnf "$WORLD_CNF" "$WORLD_HOST" "$WORLD_PORT" "$WORLD_USER" "$WORLD_PASSWORD"
  write_client_cnf "$CHAR_CNF" "$CHAR_HOST" "$CHAR_PORT" "$CHAR_USER" "$CHAR_PASSWORD"
  CLEANUP_ENABLED=1
  trap cleanup EXIT

  build_dump_options

  mkdir -p "$db_dir"

  echo "基础库版本：$safe_version"
  echo "输出目录：$output_dir"

  clone_database "$LOGIN_CNF" "$LOGIN_DATABASE" "$TEMP_REALMD_DB"
  sanitize_realmd "$LOGIN_CNF" "$TEMP_REALMD_DB"

  clone_database "$CHAR_CNF" "$CHAR_DATABASE" "$TEMP_CHAR_DB"
  sanitize_characters "$CHAR_CNF" "$TEMP_CHAR_DB"

  dump_database_gzip "$LOGIN_CNF" "$TEMP_REALMD_DB" "$db_dir/realmd.sql.gz"
  dump_database_gzip "$CHAR_CNF" "$TEMP_CHAR_DB" "$db_dir/characters.sql.gz"
  dump_database_gzip "$WORLD_CNF" "$WORLD_DATABASE" "$db_dir/mangos.sql.gz"

  drop_database "$LOGIN_CNF" "$TEMP_REALMD_DB"
  drop_database "$CHAR_CNF" "$TEMP_CHAR_DB"

  write_metadata "$output_dir"
  write_readme "$output_dir"

  (
    cd "$output_dir"
    shasum -a 256 db/*.sql.gz metadata.json README.md > checksums.txt
  )

  (
    cd "$OUTPUT_ROOT"
    tar -czf "$(basename "$archive")" "$(basename "$output_dir")"
    shasum -a 256 "$(basename "$archive")" > "$(basename "$archive").sha256"
  )

  echo "完成：$archive"
  echo "校验：$archive.sha256"
}

main "$@"
