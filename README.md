# Titan Systems / WOW60

Titan Systems 是基于 vMaNGOS 的 1.12.1 客户端定制服务端项目，当前目标是围绕 5875 客户端构建一套可复现的朋友服测试环境。

本仓库只保存服务端源码、数据库增量、导出工具和必要说明；数据库基础包、客户端 MPQ 补丁和其他大文件资源不直接提交进 Git。

## 主分支约定

本项目的定制主干分支为：

```bash
custom/titan-systems
```

`development` 和 `upstream/development` 主要用于跟踪 vMaNGOS 上游变化。后续自定义系统、暗黑玩法、泰坦碎片、客户端补丁配套数据和本地迁移都优先进入 `custom/titan-systems`。

如果需要让 GitHub 页面默认展示该分支，应在 GitHub 仓库设置中把默认分支改为 `custom/titan-systems`。不建议删除 `development`，它仍可作为上游同步参考。

## 配套项目

| 项目 | 说明 |
| --- | --- |
| Titan Systems / WOW60 | 当前服务端主项目，包含 vMaNGOS 定制代码、本地 SQL migrations 和数据库基础包导出工具。 |
| Titan-Web | 独立 Web 项目，负责注册站、账号注册、站点后台，后续可承载 Titan-updater 登录、manifest、七牛签名和下载审计接口。 |
| Titan-updater | 规划中的独立客户端更新器，负责登录、检查更新、下载 MPQ、校验 SHA256、备份替换和启动客户端。 |
| TitanUI | 独立 UI 插件项目，正式插件名为 `TitanUI`，本主项目只在打包客户端补丁时消费其正式 staging 产物。 |

## 数据库基础包

为了让其他人可以编译并运行项目，需要发布一份清洗后的数据库基础包。基础包应基于当前可运行测试库生成，但必须移除账号、角色、IP、邮件、拍卖、在线记录等现场数据。

当前导出工具：

```bash
BASELINE_VERSION=2026073102 tools/export-db-baseline.sh
```

默认输出位置：

```text
output/db-baselines/
```

基础包内容：

```text
titan-db-baseline-<version>.tar.gz
  README.md
  metadata.json
  checksums.txt
  db/
    realmd.sql.gz
    characters.sql.gz
    mangos.sql.gz
```

清洗策略：

- `mangos` 世界库完整保留为当前可运行基线，包含自定义物品、NPC、任务、掉落、暗黑系统、泰坦碎片和 migration 执行记录。
- `characters` 角色库除 `migrations` 外全部清空，只保留结构和迁移记录。
- `realmd` 登录库清空账号、权限、封禁、角色计数和在线记录；保留迁移记录、客户端版本表和本地默认 `realmlist`。
- `realmlist` 默认规范为本地开发地址，部署到公网或局域网时需要按实际环境调整。

基础包不要提交进 Git。推荐上传到 GitHub Release、七牛云对象存储或其他下载通道，并一并发布 SHA256 校验文件。

## 客户端补丁资源

5875 客户端补丁采用两层发布：

- `patch-3.MPQ`：基础资源包，放大型稳定资源，例如模型、贴图、稳定法术特效、稳定图标库和长期不变的界面媒体资源。
- `patch-4.MPQ`：滚动更新包，放完整 DBC、TitanUI、临时新增小图标和经常变化的小型界面资源。

DBC 是整表覆盖，不是增量补丁。只要 `patch-4.MPQ` 包含某个 DBC，就必须使用当前最新完整 DBC。

不再新建 `patch-5.MPQ`、`patch-6.MPQ` 等更高编号补丁，避免客户端加载优先级覆盖链变乱。

和数据库基础包一样，MPQ 不要提交进 Git。推荐作为 Release 资产或七牛资源发布。

## 数据库初始化流程

导入基础包后，按实际数据库账号执行：

```bash
mysql -uroot -p -e "CREATE DATABASE realmd DEFAULT CHARACTER SET utf8 COLLATE utf8_general_ci"
mysql -uroot -p -e "CREATE DATABASE characters DEFAULT CHARACTER SET utf8 COLLATE utf8_general_ci"
mysql -uroot -p -e "CREATE DATABASE mangos DEFAULT CHARACTER SET utf8 COLLATE utf8_general_ci"

gzip -dc db/realmd.sql.gz | mysql -uroot -p realmd
gzip -dc db/characters.sql.gz | mysql -uroot -p characters
gzip -dc db/mangos.sql.gz | mysql -uroot -p mangos
```

然后按部署环境修改：

- `run/config/realmd.conf`
- `run/config/mangosd.conf`
- `realmd.realmlist`

不要把真实数据库密码、真实 `.env`、玩家账号、角色数据或私钥提交到仓库。

## 本地 migrations

本地暗黑和自定义系统增量 SQL 放在仓库根目录：

```text
migrations/
```

这些增量使用 `YYYYMMDDNNN_说明.sql` 命名风格，由 `diablo_migrations` 表和对应脚本维护。首次安装应导入数据库基础包，再执行尚未记录的 migrations；已安装环境只执行未记录版本。

## 构建说明

本项目沿用 vMaNGOS 的 CMake 构建方式。构建前需要准备 MySQL、Boost、OpenSSL、CMake、C++ 编译器和 1.12.1 客户端数据文件。

典型流程：

```bash
cmake -S . -B build
cmake --build build
```

实际部署时还需要准备 `realmd.conf`、`mangosd.conf`、数据库基础包、migrations，以及匹配的 `patch-3.MPQ` / `patch-4.MPQ`。

## 上游项目

本项目基于 vMaNGOS：

- 上游仓库：[vmangos/core](https://github.com/vmangos/core)
- 上游开发分支：`upstream/development`

同步上游时应先在本地分支解决冲突，再合入 `custom/titan-systems`。
