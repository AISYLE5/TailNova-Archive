# TailNova 架构

[使用说明](../README.md) · [开发指南](DEVELOPMENT.md) · [核心更新与发布](CORE-UPDATES.md)

本文描述源码组织、进程边界、运行机制与安全约束。构建、测试及更新操作见对应文档。

## 组件与进程

| 组件 | 实现 | 职责 |
| --- | --- | --- |
| Android APK | Java 11、Android Views/XML | 四页界面（发送、网络、设置、系统）、账号与网络配置、发送任务、接收通知 |
| Android Root 模块 | NDK C++20 / Bionic，`tn-guard` | 核心启停、子进程监督、收件调度、更新交接、Root 控制入口 |
| Android 核心 | 适配 Android 的 Go `tailscaled` | Tailscale 网络、Taildrop、TN1 本地控制、文本传输和绕行 |
| Android 剪贴板桥 | Java DEX / `app_process` / Binder | 按需执行系统剪贴板写入、锁屏及用户状态校验 |
| Windows 客户端 | C++20 / Win32 / Direct2D / DirectWrite / COM/OLE | 每桌面会话的后台接收器、托盘、快捷键、按需 GUI 与发送窗口 |
| Linux 客户端 | C++20 / GTK4 / libadwaita / GLib/GIO | 单实例桌面应用、托盘、快捷键、后台接收与按需 GUI |
| 桌面核心 | 私有 Go `tailscale`、`tailscaled`，Windows 含 Wintun | 各自系统服务、独立节点身份、TUN、LocalAPI、Taildrop、Taildrive、绕行 |
| 桌面更新器 | [Go 程序](../desktop/updater/) | CLI 转发（Windows）、应用版本检查、核心更新与中断恢复（不常驻） |

```mermaid
flowchart TB
    subgraph A["Android"]
        APK["APK / SendService"] <-->|"su + tn-guard 控制"| G["tn-guard"]
        G <-->|"监督、TN1 请求"| AC["tailscaled"]
        AC <-->|"按需 Binder 调用"| CB["bridge.dex"]
    end
    subgraph W["Windows"]
        WC["桌面客户端"] <-->|"受保护的 LocalAPI 管道"| WS["TailNovaCore"]
        WC --> WD["按需 Taildrive 文件服务"]
        WD <-->|"注册 / 共享事件"| WS
    end
    subgraph L["Linux"]
        LC["桌面客户端"] <-->|"Unix LocalAPI 套接字"| LS["tailnova-core.service"]
    end
    AC <-->|"Taildrop"| WS
    AC <-->|"Taildrop"| LS
    WS <-->|"Taildrop"| LS
    AC <-->|"TCP 43821 文本"| WC
    AC <-->|"TCP 43821 文本"| LC
    WC <-->|"TCP 43821 文本"| LC
```

各端复用 Tailscale 的控制面、网络监控、隧道及文件传输机制。普通网络流量不经过 TailNova GUI 或独立转发代理。Android APK 与桌面 GUI 都不是网络服务本身。

## Android

### 生命周期与控制

- [service.sh](../android/module/service.sh) 在开机时启动 [tn-guard](../android/guard/guard.cpp)。监督进程等待 Android 启动完成，使用单线程事件循环（epoll、signalfd、inotify、timerfd）处理核心退出、控制请求、文件变化与维护定时器。根据模块启用状态及用户期望状态管理直接子进程；核心异常退出后退避恢复，手动停机不触发恢复。
- Root 数据目录为 `/data/adb/tailscale/`，监督套接字为 `run/guard.sock`，核心控制套接字为 `run/core.sock`，另有上游 LocalAPI 套接字 `tailscaled.sock`。核心控制使用 TN1，检查 Unix 对端 UID 为 0，控制套接字权限为 0600。
- [Root.java](../android/app/src/main/java/com/aisyle/tailnova/Root.java) 与 [Api.java](../android/app/src/main/java/com/aisyle/tailnova/Api.java) 通过 su 授权及原生会话传递参数和结果。服务运行时请求由核心处理，停机时可按需执行相应本地管理命令。
- [port-android.sh](../tools/android/core/port-android.sh) 应用 [Android 平台补丁](../tools/android/core/patches/android-core.patch)，[embed.py](../tools/android/core/embed.py) 将 [Go 桥接](../tools/android/core/bridge/) 编入上游源码。桥接复用 LocalBackend、LocalAPI 和网络事件；核心 ABI 标识为 `TailNova-ABI-1`。

### 界面和状态

[MainActivity](../android/app/src/main/java/com/aisyle/tailnova/MainActivity.java) 负责导航、生命周期和状态分发。SendPage、NetworkPage、SettingsPage 和 SystemPage 按需构建页面，CoreUpdate 管理手动检查和确认。 [StatusMonitor](../android/app/src/main/java/com/aisyle/tailnova/StatusMonitor.java) 在前台维持一条状态订阅；[核心控制实现](../tools/android/core/bridge/control_android.go) 合并 300 毫秒窗口内的轻量状态失效、独立会话失效及健康事件，发送去重的紧凑 JSON 快照，不订阅完整节点变化载荷。Android 应用先合并原始帧再解析最新快照，按变化区块更新；快照由核心在 mutex 下基于 netmap、配置和会话生成，不采集 WireGuard 流量/连接统计。核心共享文件/文本能力模型，不再将所有在线 Peer 当作同一类发送目标。断开时重新查询并按 2–60 秒退避；退出前台、Root 授权拒绝或明确停机时停止相应重连。

[PageAvailability](../android/app/src/main/java/com/aisyle/tailnova/PageAvailability.java) 以成功读取模块状态为依据控制页面开放。已确认模块后的单纯超时仍允许访问独立绕行管理入口。偏好更新使用同一核心的账号、会话代次与目标字段事务；[ControlMutation](../android/app/src/main/java/com/aisyle/tailnova/ControlMutation.java) 保留待确认状态，失败时恢复确认值。登录由 LocalAPI 授权事件驱动。连接状态来自 Tailscale，不额外探测网络健康。

### 发送与接收

- 发送页支持独立的文件与文本能力选择，按稳定本机账号记忆目标（包含离线设备）。[SendService](../android/app/src/main/java/com/aisyle/tailnova/SendService.java) 与 [SendQueue](../android/app/src/main/java/com/aisyle/tailnova/SendQueue.java) 使用文件/文本双 FIFO 通道，共享 32 个目标和 128 MiB 内存负载预算；每任务最多 2048 个 URI，并限制 Binder 授权元数据。任务绑定账号、核心会话和目标，单个前台服务显示通知，按需持有可续期唤醒锁，完成后释放。Activity 退出不打断任务。
- [Stage](../android/app/src/main/java/com/aisyle/tailnova/Stage.java) 对单目标已知长度内容直接发送；多目标仅在确认同一不可变密封文件时避免暂存，普通可变或未知长度来源安全暂存一次；文件提供器由有界隔离 worker 读取，超时不会阻塞其他通道，临时文件计入磁盘预算。SAF 文件夹 ZIP 限制 10 万项及 32 MiB 总路径，已压缩文件使用低开销存储策略，剪贴板图片转 PNG。[核心文件接口](../tools/android/core/bridge/file_android.go) 按当前账号、稳定节点 ID 和 Taildrop 权限校验，LocalAPI 响应确认完成。
- 文本通过 [ClipSubmit](../android/app/src/main/java/com/aisyle/tailnova/ClipSubmit.java) 和 [ClipBatch](../android/app/src/main/java/com/aisyle/tailnova/ClipBatch.java) 依次提交独立任务 ID；入队或完成回执丢失时关闭旧通道并查询原 ID，不重复提交正文。核心文本通道保留独立的有界队列及账号、目标与正文摘要绑定的任务 ID，保留有界的近期结果及取消记录。文件和文本均使用独立 TN1 取消请求；取消不能撤回已确认送达的内容。
- [收件实现](../tools/android/core/bridge/delivery_android.go) 只使用共享私有 inbox；不再保留全局直接收件目录及 Guard 扫描。新文件完成、核心就绪及账号事件触发导出，失败才进行有界重试。明确记录临时/目标文件身份、发布及确认事务，数据和目标目录持久化后才删除源；恢复按稳定 item ID 重试而非名称。收件按页处理，目录权威值为核心配置。APK 只允许系统 SAF 选择的实际读写授权（默认 Downloads 子目录例外），持久记录新旧授权以便崩溃后恢复；Root 再限制为所有者公共存储及合法 removable volume，不进入其他用户或受保护目录。恢复验证实际文件内容，失效目录可重新复制同一 ID，不按名称删除。

### 设备配置

Android 支持出口节点、子网路由、DNS、入站限制及 SSH、Web 客户端、无线 ADB 设置。绕行入口位于网络页，配置由 [config.go](../tools/android/core/bridge/config.go)、[policy_linux.go](../tools/android/core/bridge/policy_linux.go) 等实现解析和维护。规则使用共享 JSON 模型，匹配目的 IPv4/IPv6、协议、端口或范围、出口接口及可选本机网段，并区分核心运行和出口节点条件，规则按本机稳定 profile ID 分开保存；选定实际出口后匹配本机网段，网络事件与低频维护触发规则协调，不以网络状态触发核心重启。基础转发与绕行复用 [Android netd 路由解析](../tools/android/core/route/)，按地址族识别系统默认表和有效 metric，显式系统/VPN 安全规则优先；旧版 22000 与现代 31000 默认优先级按实际规则识别，绕行使用 18100–18163、核心使用 18200–18204 必要的策略槽；基础规则与绕行各有明确所有权和应用代次。文件格式见[模块配置](DEVELOPMENT.md#模块配置)。

## 桌面端

### 共享层

[desktop/common/](../desktop/common/) 直接编入两端 CMake 工程；[desktop.cmake](../desktop/common/desktop.cmake) 统一同职责源文件及应用版本来源。平台文件名如 `app.cpp`、`core.cpp`、`localapi.cpp`、`receiver.cpp`、`queue.cpp` 分别对应命令分发、后台协调、核心接口、监听和发送队列。

| 公共模块 | 职责 |
| --- | --- |
| [status.cpp](../desktop/common/status.cpp)、[status-events.hpp](../desktop/common/status-events.hpp) | 状态与偏好 JSON、稳定设备身份、事件筛选；离线设备只用于界面展示，不进入在线传输授权表；出口节点列表独立筛选 |
| [protocol.cpp](../desktop/common/protocol.cpp)、[local_http.hpp](../desktop/common/local_http.hpp) | 文本协议、连接与身份复核；有界 LocalAPI HTTP 响应解析 |
| [jobs.hpp](../desktop/common/jobs.hpp)、[progress.cpp](../desktop/common/progress.cpp) | 一份负载对应多个接收者，文本与文件独立通道；共用 32 个接收目标及 128 MiB 负载预算（含执行中）；逐目标进度、取消和结果 |
| [files.cpp](../desktop/common/files.cpp)、[zip.cpp](../desktop/common/zip.cpp) | LocalAPI 文件流发送；普通文件已知长度，文件夹流式 ZIP，根据条目选择 STORE 或 DEFLATE；图片走 PNG；收件临时写入、同步、无覆盖发布，复核身份后删除核心副本 |
| [ui.hpp](../desktop/common/ui.hpp)、[workspace.hpp](../desktop/common/workspace.hpp)、[theme.hpp](../desktop/common/theme.hpp)、[clipboard.hpp](../desktop/common/clipboard.hpp) | 四页导航（主页、网络、共享、设置）、共享控件和交互定义、中英文案、语义色板、剪贴板读取优先级及大小限制 |

私有 LocalAPI `/localapi/v0/tailnova-status` 由[共享核心状态模型](../tools/common/core/state.go)提供紧凑状态，支持仅身份及可选 Prefs 查询，分别暴露 Taildrop 文件、文本与出口节点能力；通过 `/localapi/v0/tailnova-peer?key=账号:节点ID` 或 `?ip=IPv4` 单节点索引查询复核发送目标和实际来源，使用同一紧凑 JSON 结构；不为单次传输枚举全网。状态/会话失效事件分别通知，后台不读每份 peer 增量。桌面发送支持「每次选择」和「按勾选」。勾选按账号与稳定节点 ID 保存（最多 32 台，含离线设备），临时选择不改变已保存目标；同一批次捕获一份剪贴板或文件路径列表，每个目标独立校验和发送。Windows 文件管理器/CLI 的请求进入统一后台队列，不另开绕过预算的发送通道。接收不受发送目标勾选限制。

后台接收器独立于 GUI 窗口：关闭设置窗口释放可见界面并停止全量状态刷新，后台保留轻量会话失效监听，不关闭托盘、快捷键、发送任务或接收；退出客户端才停止桌面收发，核心系统服务独立运行。自动收件使用 LocalAPI 长等待，不维持常驻收件 CLI；失败按 10、20、40、60 秒退避，成功或配置变更后重置。网络、服务及桌面会话事件驱动监听重绑。

三端调用 [共享 inbox 端点](../tools/common/core/inbox.go)：每个本机档案使用独立私有收件目录，就绪文件拥有由实际文件 generation 与档案派生、跨核心重启稳定的 64 字符十六进制 ID。列表按有序 ID 游标分页，单条异常不阻断其他收件；GET/DELETE 以该 ID 和当前账号/会话授权；同名新文件拥有不同 ID；核心在发布与 compare-delete 的共享锁内复验实际文件身份，读取过程接受会话撤销，确认删除要求核心持久化目录/元数据。客户端先持久化临时文件身份和目标路径，独占、不覆盖地发布并同步目标目录，写入按 item ID 的 COMMITTED 事务才确认源项，核心返回持久确认或已持久消失后才退休事务。中断后根据持久化记录与文件身份恢复，仅重试已发布项的 token ACK，不删除新同名源。发布结果无法确定时保留源并提示核对。桌面收件仍在普通用户进程执行，不授权系统服务随意写入用户目录。

桌面上传、ZIP 流和本地文件导出采用 5 分钟读写停滞限制，Android 上传依据管道读取和对端进度续期。单次传输总上限为 24 小时，Java 看门狗另留 30 秒。桌面删除确认最多等待 5 秒，Android 最多等待 10 秒。独立的收件长等待与传输期限分开。

### 平台适配与核心隔离

| | Windows | Linux |
| --- | --- | --- |
| 自带服务 | `TailNovaCore`（SCM） | `tailnova-core.service`（systemd） |
| 官方服务（仅监测） | `Tailscale` | `tailscaled.service` |
| 隧道接口 | TailNova 网卡 | `tailnova0` |
| LocalAPI | TailNova 专用受保护命名管道 | `/run/tailnova-core/tailscaled.sock` |
| 客户端配置 | HKCU 下 TailNova 配置 | XDG 配置目录下 `tailnova/config.ini` |
| 事件与交互 | SCM、地址变更、WTS 会话通知；Win32 托盘与全局快捷键 | systemd D-Bus、netlink、会话通知；GDK4 剪贴板、XDG GlobalShortcuts、StatusNotifierItem/DBusMenu |

Windows [core.cpp](../desktop/windows/core.cpp) 与 Linux [core.cpp](../desktop/linux/core.cpp) 协调后台收发；对应平台的 [Windows LocalAPI](../desktop/windows/localapi.cpp) 和 [Linux LocalAPI](../desktop/linux/localapi.cpp) 仅访问自带核心。Windows 的常驻 IPN 会话还负责维持登录用户的连接；Linux 独立系统服务不依赖 GUI。锁屏验证使用系统会话来源，未知状态不自动提交剪贴板；发送绑定触发时的内容代次，最终提交绑定可撤销会话。Windows 剪贴板读取由有界短寿命同用户 helper 隔离，不增加驻留进程。

[Windows 核心补丁](../desktop/windows/core-overlay.json) 和 [Linux 核心补丁](../desktop/linux/core-overlay.json) 从服务名、节点状态、LocalAPI、网卡、DNS、路由、防火墙规则等方面隔离官方核心。自带核心在启动和运行过程中监测官方服务实际活动状态；官方服务仍活动或无法安全确定状态时采取保护性停机。不会主动操作官方服务，也不因官方服务停止而自动恢复自身。两服务启动及网络配置均为异步，不能将该保护解释为绝无瞬时竞争。

[桌面绕行实现](../desktop/common/core-bypass.go) 与 Android 共用结构化规则解析器，最多 32 条规则、64 个选择器。桌面规则保存在当前核心 profile Prefs，逐条启停；原子预期账号、会话及配置比较避免并发覆盖。两端保护受管理策略和受保护路由。Linux 支持双栈目的/协议/端口范围策略路由，使用专属所有权标记的路由和限定 CGNAT 返回流量防火墙例外；Windows 支持双栈地址排除及指定出口接口，保存专属路由恢复记录并等待 WFP 反馈。接口与目的路由变化事件按受影响的前缀触发增量配置，稳定选择器及专属表所有权保留；Windows 固定出口保护独立于出口节点 kill-switch，WFP 子进程使用唯一命令代次确认，退出立即使已应用状态失效，实际状态确认后才展示生效。不新增独立后台程序。

### Taildrive

桌面共享页展示本机 `drive:share`、远端 `drive:access` 权限及本机共享列表，未知权限不视为未开通。Windows [taildrive.cpp](../desktop/windows/taildrive.cpp)、Linux [drive-pane.inc](../desktop/linux/drive-pane.inc) 共用 [原生 C++ Taildrive 客户端](../desktop/common/drive.cpp)，通过私有 LocalAPI 读写共享，不再启动 Python 助手，使用系统目录选择器；新建、重命名及停止共享以账号/会话/本机文件所有者及完整旧共享作为原子条件，不能覆盖并发创建的同名共享。Linux 普通本机用户的共享路径和所有者在状态、偏好与通知序列化入口均按 owner 过滤。停止共享不删除本地文件。

Windows 由托盘按实际 IPN 共享事件启动 [core-drive.go](../desktop/windows/core-drive.go) 中的普通用户 WebDAV 文件服务；随机回环端口和密钥注册绑定当前用户、账号及 IPN 会话，使用 Job Object 回收子进程。退出托盘、有效桌面会话失效、账号切换或最后一项共享撤销时停止旧服务。Linux 使用核心的上游共享文件服务；共享页仅在需要读取或修改时派发有界的后台原生任务，关闭或隐藏后不维持额外进程或空闲线程。

三端远端访问入口均只复制上游 WebDAV 地址 `http://100.100.100.100:8080/`，由外部 WebDAV 客户端访问。实际读写权限由 Tailnet 策略决定；Android 不发布本地文件夹。

## 剪贴板直传

### 传输协议与授权

| 项目 | 约定 |
| --- | --- |
| 监听 | 尾网 IPv4 上的 TCP 43821。Android 绑定 `tailscale0`，Windows 使用 TailNova 网卡接口索引，Linux 绑定 `tailnova0` IPv4；地址或接口变化时重绑 |
| 请求 | 每连接一次 HTTP PUT，路径 `/clipboard/<目标UserID>:<目标NodeID>`；固定请求头、Content-Length、UTF-8 纯文本 1–262144 字节且不得含 NUL |
| 握手 | 对端通过首轮校验后返回 `100 Continue`，发送端才发送正文 |
| 完成 | `204 No Content` 表示桌面剪贴板写入成功；`202 Accepted` 表示桌面锁屏暂存或 Android 系统写入调用完成（不代表输入法已读取） |

由 [Android 协议](../tools/android/core/bridge/protocol.go) 和 [桌面协议](../desktop/common/protocol.cpp) 实现。发送端和接收端依据 Tailscale 状态检查真实连接地址、节点、账号与在线状态；文本限定同账号、无标签、非本机的 Windows、Linux、Android 对端，写入前再次校验。正文发送后超时或连接断开不会自动重发。文件、文件夹和图片另走 Taildrop。

**信任边界：** 文本依赖 Tailscale 隧道加密与访问策略，无独立应用层加密或配对。同账号且能访问端口的对端程序可以尝试写入；应使用 Tailnet 访问策略和防火墙限制端口，不转发至公网。

### 锁屏和会话

桌面锁屏期间在当前会话内存暂存最新一条文本；解锁时复核节点身份及核心后写入。接收器退出或身份失效即丢弃待写文本。Windows 非活动会话不能正常接收。

Android 由 [clipboard_android.go](../tools/android/core/bridge/clipboard_android.go) 按需调用 Java 剪贴板桥，在主用户可用时尝试系统写入。锁屏写入后，[ClipRefresh](../android/app/src/module/java/com/aisyle/tailnova/ClipRefresh.java) 最多保留最新一条 120 秒，优先监听解锁事件并作有界检查；确认网络权限和原剪贴板标记后至多补写一次。系统校验与写入不是原子操作，仍可能覆盖并发复制的内容。

## 共享核心私有协议 v1

[tools/common/core](../tools/common/core) 向三端注入同一套能力、会话代次、配置事务、收件项 ID 和传输保护。UI 仅接收所需状态，私有协议为 1；通过上游 Hostinfo 的 `tailnova-v1` 应用标记精确识别同版本私有文本能力，普通 Taildrop 文件能力仍以原授权为准；账号键在同档案重启后稳定，32 位十六进制会话代次在登录档案、节点或核心状态变化时轮换，并取消旧会话的进行中请求。设备快照直接来自 netmap 及其索引；普通文件上传用 caller-assigned manifest ID，不按名称猜测进度；核心进度历史有界且专用订阅才传送进度。无兼容旧私有协议的分支。

三端剪贴板共享授权、会话、协议和文本上限，平台保留原生 socket/剪贴板适配，入口采用 2 秒头部、12 秒完整连接期限，最多 4 个并发且每个源最多 1 个。无需主动探测、应用级自动绕行或额外守护程序。
