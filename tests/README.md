# TailNova 测试指南

默认测试使用临时目录、合成数据、回环连接和隔离的系统接口。不安装应用、不登录 Tailnet，也不更改真实服务、账户、网卡或共享目录。实际设备和安装包验收另行执行。

## 统一入口

从仓库根目录运行（Linux 可使用 `python3`）：

```sh
python tests/run.py --list
python tests/run.py quick
python tests/run.py all
```

| 测试组 | 保留的主要回归 |
| --- | --- |
| `quick` | Python 打包与签名夹具、Android JVM、Go bridge/updater |
| `android` | JVM/SDK、Go bridge/路由；Linux 另测模块安装、Root Guard |
| `android-runtime` | Linux 模块安装、Guard 和中继，无需 JDK/SDK |
| `desktop` | 本机原生构建、必要窗口交互、文件/剪贴板互操作、Taildrive、安装事务、updater 和核心 |
| `desktop-core` | 固定上游 overlay、路由策略、会话、安全收件和核心冲突回归及 CLI 编译 |
| `packaging` | 签名、哈希、版本/架构、缓存、归档和包布局 |
| `artifacts` | 只读验证 `dist/` 中实际七件安装制品和可选核心候选包 |
| `release` | 离线核对正式 APK 证书、安装包内置公钥和架构、安装包签名清单、四份候选清单及五个核心包 |
| `all` | 本机所有默认源码测试，不含真实设备及制品验收 |

`desktop --no-build` 或 `all --no-build` 使用现有原生测试二进制。首次运行桌面核心回归前可执行 `python tools/desktop/warm_core.py` 在线校验并预取固定 Go 模块；核心回归本身离线运行。Go 通过 `GO` 或 PATH 指定，Java 通过 `JAVA_HOME`，Android SDK 通过 `ANDROID_SDK_ROOT` 或 `ANDROID_HOME` 指定。Windows 需要 PowerShell 7，Linux GTK 测试需要 Xvfb 与 D-Bus。

必需断言或编译失败必须导致测试失败，不以跳过代替修复。入口清理来自外部实机验收、交叉编译和过滤测试的环境变量。GitHub Actions 对 Android、Linux amd64/arm64、Windows amd64/arm64 运行默认回归。

## 必要的测试边界

- 三端账号/会话变更、过期修改拒绝、独立文件/文本能力。
- 绕行解析、优先级、接口与路由变化、受保护策略，以及规则应用/撤销。
- 实际原生传输、取消、错误处理、按文件 ID 的收件事务、同名与中断恢复，独立 ZIP 内容校验。
- 原生账户、发送选择、必要网络设置及共享操作；界面视觉细节不再以截图矩阵进行自动化验证。
- 安装中断恢复/回滚、核心签名、防篡改、制品和架构一致性。

Go `*_test.go` 随相应源码包保存；Java、C++、脚本及专用 fixtures 位于 `tests/`。两桌面共用数据与协议夹具，仍运行真实平台 API。失败的原生 fixtures 保留供诊断。

## 单独运行

- Android：`python tests/android/test.py jvm` 或 `python tests/android/test.py sdk`；默认 `all`。Linux 可单独运行 `sh tests/android/module.sh`、`python3 tests/android/guard.py`。
- Windows：`pwsh -NoProfile -File tests/desktop/windows/test.ps1`，支持 `-SkipBuild` 和 `-FixturesOnly`。详见 [Windows 说明](desktop/windows/README.md)。
- Linux：`bash tests/desktop/linux/test.sh`，支持 `--no-build`。GTK 测试通过 `gtk-fixture.sh` 启动私有显示、D-Bus 与 HOME/XDG，不直接在真实桌面运行测试程序。
- Go：`go -C tools/android/core test ./bridge` 和 `go -C desktop/updater test ./...`。

## 制品与真机验收（非默认）

- `python tests/run.py artifacts` 验证已有安装制品，不触发打包/安装。参见 [打包测试](packaging/README.md)。
- `python tests/run.py release` 需要[已签名的本地候选集](../docs/CORE-UPDATES.md#首次安装制品的独立签名)。Linux 可用 `TS_ANDROID_CORE=/path/to/tailscaled-arm64 bash tests/android/install.sh dist/TailNova-1.0.0.zip dist/core dist/feeds/android-core-update.json` 离线模拟精简安装，使用实际签名清单和本机编译的同源校验器。
- Android：真机核对 Root、不同系统版本、Wi-Fi/移动数据、锁屏、进出后台、重启、共享目录及可移动介质。实际内核绕行验证需要显式设置 `TN_NETNS=1` 及私有 `TN_TEST_DIR`，并在隔离网络命名空间执行。
- Windows/Linux：真机核对系统服务冲突、接收器生命周期、真实策略路由/防火墙、剪贴板、文件、Taildrive。首次发布前验证原生系统安装、升级及卸载，并人工检查中英文、浅深色、窄宽窗、缩放与可访问性。

专用环境 tests 不能代替日常隔离回归；日常 CI 也不能代替真实设备验收。
