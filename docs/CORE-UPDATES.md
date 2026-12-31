# 核心更新与发布

[架构](ARCHITECTURE.md) · [开发指南](DEVELOPMENT.md)

本文描述设备更新行为、公开更新清单和发布工作流。本地应用打包与种子维护见[构建](DEVELOPMENT.md#构建)。

## 版本和更新通道

TailNova 应用/模块版本、Tailscale 上游核心版本、三端核心打包修订独立管理。核心更新不更新 APK、Android 模块、桌面程序、更新器本身或节点认证状态。

| 更新对象 | 公开清单 | 消费方 |
| --- | --- | --- |
| Android 模块 | [android-module-update.json](../feeds/android-module-update.json) | 模块管理器（地址见 [module.prop](../android/module/module.prop)） |
| Android ARM64 核心 | [android-core-update.json](../feeds/android-core-update.json) | 精简模块安装器、设备核心更新器 |
| Windows / Linux 应用 | [desktop-app-update.json](../feeds/desktop-app-update.json) | 桌面应用版本检查器 |
| Windows / Linux 核心 | [desktop-core-update.json](../feeds/desktop-core-update.json) | 本机核心更新器（windows-amd64、windows-arm64、linux-amd64、linux-arm64） |

`feeds/` 存放公开更新清单，`status: unpublished` 表示占位、尚无该通道可下载的公开版本。目前 refactor 的核心清单均未发布；测试设备应离线构建并手动安装配套版本。实际发布状态以清单内容为准；协议 1 不接受其他协议或未签名的高权限核心更新清单。[desktop/core-lock.json](../desktop/core-lock.json) 指定三端默认构建的上游版本。Android 构建可显式指定上游标签，公开更新通道仍独立管理。

两种核心使用同一个 GitHub Release：固定标签 `core`、Prerelease、非 Latest；Android 资产名包含 ABI、上游版本和打包修订；桌面资产名包含上游版本和修订，清单声明协议。HTTPS、固定仓库、严格归档完整性和 SHA-256 之外，核心更新清单使用独立 Ed25519 签名；客户端内置受信任公钥，不接受未签名或不兼容协议的高权限核心。

## Android 核心

### 设备端行为

完整模块内置 ARM64 核心，可离线安装；精简模块从公开核心清单解析版本并在安装时下载、校验核心，通道未发布时应使用完整模块。安装器预先验证全部组件，锁定新旧更新器 inode，持久化安装事务后才切换目录；未完成的事务在下次安装恢复，在恢复完成前 guard 与 boot 拒绝启动混合代次。后续更换核心由[设备更新器](../tools/android/core/bridge/update_android.go)处理，不替换 APK 或模块文件。

系统页「软件」显示模块和核心版本，「检查更新」直接进入检查及满足条件时的安装流程，而非仅查询。Root 终端命令如下：

| 操作 | 命令 |
| --- | --- |
| 查询新版，不替换核心 | `tailscaled.update check` |
| 查询当前、最新、上次检查和备份版本 | `tailscaled.update status` |
| 检查并安装符合条件的新核心 | `tailscaled.update run` |
| 恢复本机保留的上一版 | `tailscaled.update rollback` |

Android 系统页先调用 `update-check` 获取清单。后端返回 `available`、`installable` 和最早安装时间 `installAfter`（Unix 秒），状态页从本地清单按同一规则计算。等待期内显示目标版本和本地时间。可安装时，确认框列出当前版本、目标版本及重启影响。用户确认后才发送 `update <版本>-r<修订>`，清单版本变化时重新确认。后台调度独立运行。

更新器先比较上游版本，再比较独立打包修订，只安装严格更新且距公开清单 `publishedAtEpoch` 已满 6 小时的版本。查询可在等待期内报告可用新版；并不意味着立即安装。自动更新默认开启，每 24 小时检查一次（配置见[模块配置](DEVELOPMENT.md#模块配置)），仅在模块启用且服务期望运行时调度；网络错误后约 1 小时重试，未发布清单按正常周期检查。手动查询也会读取在线清单，不能当作无网络的本地状态检查。

更新步骤：

1. 读取固定仓库和标签的 HTTPS 清单，验证 Ed25519 签名、协议、版本、修订、发布时间及 ARM64 资产名。
2. 下载 `tailscale_<版本>_abi1_r<修订>_arm64.tgz` 和同名 `.sha256`，核对 SHA-256。归档仅允许一个普通 `tailscaled` 文件；更新器限制压缩包大小为 64 MiB、解包核心为 128 MiB。
3. 写入 `tailscaled.new`，检查 `--tailnova-info` 返回的 `TailNova-ABI-1` 及准确版本与修订，设置权限和 SELinux 标签。
4. 通过硬链接保存当前核心为 `tailscaled.prev`，再原子重命名替换核心。更新由独立进程执行，运行中的核心交由 [tn-guard](../android/guard/guard.cpp) 刷新并等待新控制套接字；启动失败时尝试恢复备份。手动停机状态不因更新被启动。

互斥锁防止重复安装、回滚及模块替换冲突。回滚只恢复本地上一版文件；网络连通性、DNS 或远端设备是否可达不是更新成功条件，也不会单独触发核心回滚。

### 构建和工作流

[Android 构建脚本](../tools/android/core/build-binaries.sh) 使用目标稳定标签的上游源码、移植补丁及 TN1 桥接，交叉编译 Android ARM64 核心，执行二进制检查，生成：

- `dist/tailscale_<版本>_abi1_r<修订>_arm64.tgz`；
- `dist/SHA256SUMS`、`dist/latest.json`（本地候选元数据）；
- `build/seed-bin/tailscaled-arm64`（通过校验后刷新完整模块的种子）。

本地示例（版本仅作示例，非公开通道版本）：

```sh
bash tools/android/core/build-binaries.sh v1.106.7 2
go -C tools/android/core test -mod=readonly -count=1 ./bridge
python3 tests/android/check_core.py dist --seed build/seed-bin/tailscaled-arm64
```

[core-update.yml](../.github/workflows/core-update.yml) 每日 16:00 UTC（北京时间次日 00:00）解析上游稳定 Release；定时任务仅在上游版本和打包修订比已发布清单更新或清单明确尚未发布时才构建。手动触发时选择 `platform=android` 或 `both`，可指定 `version`（可带 v 前缀），留空解析最新稳定 Release。

构建作业仅需内容读取权限，运行 Go 主机回归、归档夹具、移植构建和核心成品检查，生成 `android-core-candidate`。手动触发的 `publish` 默认 false；仅在明确准备发布并通过原生回归门禁时选择 true。发布作业从最新 main 复核候选，更新成功后追加 `tailscale_<版本>_abi1_r<修订>_arm64.tgz` 及 `.sha256`、`.LICENSE`、`.json` 三个同名附属资产；最后用 [feed.py](../tools/android/core/feed.py) 在候选元数据上补充 `repo`、`publishedAtEpoch` 并推进公开清单。手动构建旧版可以进行本地验证，但不会上传旧候选或回退清单；同一版本、协议和修订重复发布不修改发布时间；更改包装或补丁必须增加修订。发布端只认可当前协议和带修订号的资产名；测试设备应手动更换配套版本。APK、模块、核心和更新清单必须配套，先发布核心并核验在线清单，再分发精简模块。故障报告作业独立拥有 Issue 写权限。

## 桌面更新

### 应用版本检查

设置页「TailNova 版本」检查应用清单，[app_check.go](../desktop/updater/app_check.go) 校验 schema、仓库、状态、版本和本机平台。适配本机的新版本存在时，仅在用户确认后打开对应 `v<应用版本>` Release 页面；不下载、提权或执行安装器。网络失败与未发布、无新版分别处理。

正式发布时，先准备 `v<应用版本>` Release 和各平台安装包，再将应用清单写为 schema 1、repo `AISYLE5/TailNova`、status `published`、version（稳定 x.y.z）及 `platforms`（仅列实际已发布的平台键）。Android 模块清单由模块管理器使用。两者均不由核心发布工作流推进。

### 核心更新及恢复

自带核心的离线种子随完整桌面安装包安装。设置页「Tailscale 内核」显示运行中 daemon 返回的版本，无法读取时不以种子冒充运行版本；独立更新器以磁盘中的 `core/seed.json` 比较已安装核心。Windows PATH 上的 `tailnova` 为 CLI/更新器入口，Linux 的 `/usr/bin/tailnova` 脚本分发网络命令、更新和桌面动作。

| 操作 | 命令 |
| --- | --- |
| 检查核心更新（不提权） | `tailnova update --check` |
| 安装核心更新 | Windows 管理员终端：`tailnova update`；Linux：`sudo tailnova update` |
| 恢复中断的更新事务 | Windows 管理员终端：`tailnova update --recover`；Linux：`sudo tailnova update --recover` |
| 查看 CLI 与运行中的 daemon 版本 | `tailnova version --daemon` |

GUI 在确认版本后才请求系统授权，并在授权进程中核对确认的版本与修订，避免自动安装已经改变的候选。CLI 直接安装时需管理员权限。

[桌面核心更新器](../desktop/updater/main.go) 按上游版本、再按数值修订（r1、r2 …）比较防降级；当前 ABI 1 构建种子为 r2，清单及种子必须声明 protocol=1；旧或无有效签名的在线候选不可覆盖当前核心。清单采用 schema 1，包含 repo、status、protocol、version、revision、签名以及按平台键索引的大小和 SHA-256。仅从固定 `core` Release 下载与本机匹配的资产；HTTPS 重定向受允许域名限制。

更新器在受保护安装目录的私有暂存区校验 ZIP 大小、SHA-256、固定成员列表、成员大小和哈希、版本、修订、PE/ELF 架构，然后执行目录切换：

1. 写入 `.core-was-running` 记录服务原状态；仅在服务先前运行时停止自身服务。
2. 将 `core/` 改名为 `.core-previous/`，把已验证的新核心放到 `core/`。
3. 仅恢复先前运行的服务，并通过私有 LocalAPI 核对确切的 daemon 版本；启动或版本检查失败时尝试恢复旧核心及原服务状态。
4. 成功后先移出备份目录，再删除事务标记和旧文件。不会长期保留可任意降级的备份。中断后使用 `--recover` 处理事务标记及本地备份。

若官方 Tailscale 冲突保护或核心正常停机导致自带服务预期停止，允许已验证新文件保持安装，不以此为由重启旧核心。原先停止的服务保持停止；处理冲突后用户手动启动服务。这里的启动校验仅检查本机 daemon，不验证 Tailnet 连通性。

Windows 的 [安装事务](../desktop/windows/install-transaction.ps1) 与核心更新共用独占文件锁；完整安装包先解包、验证，再记录旧文件及服务状态并切换。安装中断后重新运行安装包处理其事务；若提示独立核心事务未完成，则先使用 `tailnova update --recover`。Linux 更新器与 apt/dpkg 使用同一后端锁文件上的 POSIX 记录锁互斥，[软件包脚本](../desktop/linux/package-prepare) 拒绝覆盖未完成的核心事务。不要删除锁文件或手工清理事务标记。完整应用安装包始终部署该包所带种子，独立更新后仍可覆盖安装，也可再次检查核心更新。

### 桌面候选包和工作流

[core-update.yml](../.github/workflows/core-update.yml) 支持三类触发：

- 定时（每日 16:00 UTC）：检查上游稳定 Release，候选必须不低于构建锁、且比公开清单更新；
- 正式应用 Release 发布（排除 prerelease 和 `core`）：按构建锁版本和当前包装修订判断是否需要核心候选，标签触发仅验证，不直接发布（发布限制 main）；
- 手动：选择 `platform=desktop` 或 `both`，指定 version（留空时仅桌面端使用构建锁，双端使用上游最新稳定版）、revision（默认 2）及 publish（默认 false；明确发布时才设 true）。

准备作业只解析一次版本和锁，执行共享打包及更新器测试。四平台矩阵使用同一锁编译核心和生成 ZIP；原生 Windows ARM64 对真实候选包执行更新事务测试及 CLI/daemon 冒烟；汇总作业校验四平台资产、构建清单，并在 Linux AMD64 执行更新事务测试。所有步骤成功才上传 `desktop-core-release-candidate` 供发布作业消费。工作流不修改仓库中已提交的构建锁。

本地等效资产构建（使用 [构建锁](../desktop/core-lock.json) 的版本；下列 1.106.7 为当前锁的示例，修改锁后同步替换命令中的版本）：

```sh
python tools/desktop/release.py build windows amd64 2 dist/core-v1.106.7-r2
python tools/desktop/release.py build windows arm64 2 dist/core-v1.106.7-r2
python tools/desktop/release.py build linux amd64 2 dist/core-v1.106.7-r2
python tools/desktop/release.py build linux arm64 2 dist/core-v1.106.7-r2
python tools/desktop/release.py feed 1.106.7 2 dist/core-v1.106.7-r2
```

[release.py](../tools/desktop/release.py) 输出四个 `tailnova-core-<系统>-<架构>-v<版本>-r<修订>.zip` 和候选 `desktop-core-update.json`。发布作业将后者复制为 `desktop-core-v<版本>-r<修订>.json`，随 ZIP 一同上传；同一上游版本改变补丁或资产内容时须增加修订。

## 公开发布的一致性

定时任务只解析一次上游版本，Android 和桌面端分别判断是否需要构建。手动触发默认选择 `both`。两端共用一个发布作业，使用并发组 `tailnova-core-publication`，且只有发布作业拥有内容写权限。[core_release.py](../tools/core_release.py) 初次创建非 Latest 的预发行草稿，读取并核对远端资产，上传缺失的版本化资产，确认 GitHub 返回的大小、SHA-256 和 uploaded 状态后公开草稿。Android 归档固定 tar/gzip 元数据，不随文件时间、构建机 uid/gid 变化。已存在同名已上传资产必须完全匹配，绝不覆盖；仅对重新查询确认仍为 0 字节且无摘要的 `starter` 上传占位执行清理，并重试缺失资产。固定 Release 必须允许追加，不可变 Release 将导致发布失败。

发布作业从最新 main 复核各端已验证的资产，将有更新的清单合并为一次提交。单端构建或资产发布失败时，另一端仍可独立更新。没有清单变化时不提交。分支在此期间被推进时，最多尝试三次，均从新 main 重查，不强制推送、不降低版本（桌面含修订）。桌面旧版或相同版本/修订不进入发布。工作流保留历史资产和应用安装包。

## 更新验证

- Android：Go 主机测试、[候选包检查](../tests/android/check_core.py)，专用设备上核对 `tailscaled.update check`、`tailscaled.update status`、实际更新和回滚。双栈 DNS、SSH 身份与真实网络恢复须另行验收。
- 桌面：`go -C desktop/updater test -mod=readonly -count=1 ./...` 验证 feed、版本顺序、归档、服务状态、更新及恢复；测试环境变量 `TAILNOVA_TEST_ARCHIVE` 指向本机架构的真实候选 ZIP 可运行额外更新事务检查。Linux 需将候选四平台清单放在 ZIP 同目录，测试在临时状态目录及私有 userspace socket 启动 daemon，不使用实际登录状态。
- 安全源码回归与专用设备验收的区别、其余测试入口见[运行测试](DEVELOPMENT.md#运行测试)。

## 签名密钥与发布门禁

- [正式签名身份](../tools/release-identity.json) 仅保存 Ed25519 公钥和 APK 签名证书 SHA-256。Actions 从同一提交读取公钥，发布作业在 `core-release` 环境中核对 `TAILNOVA_RELEASE_PRIVATE_KEY`。本地正式构建设置 `TAILNOVA_RELEASE_BUILD=1` 和匹配的 `TAILNOVA_RELEASE_PUBLIC_KEY`。开发包缺少公钥时无法使用在线核心更新，也不能用于精简模块安装。
- 发布环境 secret `TAILNOVA_RELEASE_PRIVATE_KEY`：用户独立保管的 Ed25519 PKCS#8 PEM 私钥，严禁入库或嵌入客户端。CI 仅在发布作业中写临时文件并在签名后清理。
- 本地签名工具 `python tools/core_sign.py desktop|android PATH` 读取 `TAILNOVA_RELEASE_PRIVATE_KEY_FILE` 和受信公钥。先完成候选验证再签名，不能替换同名发布内容。
- 发布 APK 还需固定的 `TAILNOVA_KEYSTORE`、`TAILNOVA_KS_PASS` 和 `TAILNOVA_APK_CERT_SHA256`。
- [native-ci.yml](../.github/workflows/native-ci.yml) 处理 push/PR 原生及核心回归；高权限核心发布只能在 main 并通过实际回归门禁后进行。

### 手动构建和发布应用

在 Actions 中选择 [app-release](../.github/workflows/app-release.yml)，从 `main` 运行。应用版本和 Android versionCode 取自 `android/module/module.prop`。工作流只接受手动触发，推送、定时任务和核心发布均不会触发它。

默认 `publish=false`。三端原生回归和桌面构建通过后，工作流使用正式证书签署 APK，并以 Ed25519 签署七件安装包的总清单。Windows 和 Linux 使用总清单验签，不生成 Authenticode 签名或 APT 仓库签名。工作流校验实际安装包、核心候选及签名，离线模拟完整和精简模块安装。可在本次运行的 Artifacts 中下载 `signed-app-<提交 SHA>`，保留 14 天。默认运行没有仓库写权限。

首次使用前在仓库 Settings → Environments 配置以下两个环境。将部署分支限制为 `main`，为正式发布设置审查人。两种运行模式都需要正式签名配置。只通过环境 Secrets 提供私密材料。

| 环境 | Secret | 内容 |
| --- | --- | --- |
| `app-release` | `TAILNOVA_KEYSTORE_BASE64` | 正式 APK 签名库的单行 Base64，别名 `tailnova` |
| `app-release` | `TAILNOVA_KS_PASS` | 签名库与别名共用的密码 |
| `app-release` | `TAILNOVA_RELEASE_PRIVATE_KEY` | 与正式公钥匹配的 Ed25519 PKCS#8 PEM，包含首尾行并保留换行 |
| `app-publish` | 无 | 仅显式发布时进入，使用本次作业的 `GITHUB_TOKEN` |

`core-release` 的环境 Secret 不会自动共享给 `app-release`。仓库须允许发布作业获得 `contents: write` 并按分支规则将两份应用清单快进更新到 `main`。工作流不使用个人访问令牌。

正式发布前先通过核心工作流发布与候选包匹配的核心。确认应用版本和 Android versionCode 已递增，再勾选 `publish`。本次运行会重新构建并签名，可在批准 `app-publish` 前下载本次候选进行验收。发布作业在独立环境重新验签，核对线上核心清单及资产，并确认 `main` 仍指向触发提交。它只向 `v<版本>` 草稿上传七件安装包、总校验文件和签名清单。核对九件资产的远端大小和 SHA-256 后才公开为正式版，再次核验后仅提交 Android 模块和桌面应用两份清单。

已有同名标签或草稿时工作流会停止，不会覆盖资产。若上传中断，先核查草稿。若正式版已经公开但清单提交失败，保留已发布版本，核验资产后从该次候选的 `feeds/` 中单独同步两份应用清单。不要重复发布同一版本。

### 首次安装制品的独立签名

首次发布先在本地汇集七件安装包和校验清单。Android 核心目录需要 `latest.json`、`SHA256SUMS` 和对应的 ABI 1 TGZ，桌面核心目录需要与 `desktop/core-lock.json` 和 `CORE_REVISION` 匹配的四个 ZIP。设置上述正式签名变量后运行以下命令。

```sh
python tools/release.py prepare <Android核心目录> <桌面核心目录>
python tests/run.py release
```

准备命令在 `dist/core/` 汇集核心资产，在 `dist/feeds/` 生成四份候选清单，并签署安装包清单。它不会修改仓库的公开清单。离线复验只需要公钥、OpenSSL、Android 构建工具及本机解包工具。重新构建任一安装包后都要重新签名。Android 清单的发布时间参与签名，应在实际核心发布时重新生成。

先发布核心并确认公开清单已生效，再通过已配置代理的 GitHub CLI 运行 `python tools/release.py check --online`。它只读检查 main 的两份核心清单及 core Release 上的五件对应资产。未发布时禁止分发精简模块。应用安装包和签名清单上线后，才将两份应用更新清单同步到 `feeds/`。模块管理器默认下载完整包。

核心在线更新签名不能保护被整体替换的初始安装包。完成 Windows、Linux 两架构及 Android APK/精简/完整模块共七个制品的构建和校验后，发布者应在独立保管私钥的受信环境汇集它们并签署：

```sh
# 公钥与私钥文件路径通过上述环境变量配置；不得将私钥或密码写入仓库。
python tools/install_manifest.py sign dist <应用版本>
# 验证下载的一个或多个安装包；公钥必须从独立受信渠道获得。
python tools/install_manifest.py verify dist/TailNova-<应用版本>-installers.json --public-key <独立确认的64位十六进制公钥> dist/<安装包文件名>
```

该命令只签本地文件，不自动上传 Release 或更新 feed。公开发布签名清单与七个安装文件，公钥指纹应从独立渠道确认；不要将下载服务器同时提供的公钥作为唯一信任来源。CI 的 `core-release` 环境需要在仓库设置中配置主分支限制、受信审查人及签名 secret；密钥轮换须以此前可信渠道发行新的完整安装包。Windows Authenticode、Linux 已签名软件仓库等平台原生签名可作为额外验证。

桌面原生 CI 先运行 `python tools/desktop/warm_core.py`，使用 Go checksum DB 和固定模块 SHA 校验并预取依赖，再运行原有断网 fixtures。Android CI 优先使用 runner 已安装的 API 34 `android.jar`，仅缺失时通过 SDK 中的 sdkmanager 安装。
