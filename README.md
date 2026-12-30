# TailNova

简体中文 | [English](docs/README.en.md)

基于 Tailscale 的跨平台文件、文本传输与 WebDAV 共享，支持 Android、Windows 和 Linux，自带 Tailscale 内核，无需安装官方客户端。

## 安装

Android 端需要已 Root 的 ARM64 设备，系统版本为 Android 8.0 或更高。在 Magisk 或 KernelSU 管理器中安装模块。请使用同一版本的 APK 和模块。精简模块需要在线清单提供匹配的核心，若无法验证，请改用完整模块。

| 文件 | 用途 |
| --- | --- |
| `TailNova-<version>-full.zip` | Android 完整模块，无需额外下载 |
| `TailNova-<version>.zip` | Android 精简模块，需[联网下载](feeds/android-core-update.json) |
| `TailNova-<version>.apk` | Android 独立界面安装包，需搭配模块使用 |
| `TailNova-<version>-amd64.exe` | Windows AMD64（x86-64，常见） |
| `TailNova-<version>-arm64.exe` | Windows ARM64 |
| `TailNova-<version>-amd64.deb` | Linux AMD64（x86-64，常见） |
| `TailNova-<version>-arm64.deb` | Linux ARM64 |

## 文件传输（Taildrop）

文件、图片及文件夹通过 Taildrop 发送，目标设备须在线并获得 Taildrop 授权（可以是 Tailscale 策略明确授权的其他账号）。文本通过加密隧道直传，仅限同账号、未标记、具有 Tailnet IPv4 且声明当前 TailNova 文本协议的 Android / Windows / Linux 设备（不额外探测对方服务）。界面分别显示文件与文本能力，锁屏也可接收。

- Android：在 TailNova 中发送内容，或从其他应用分享到 TailNova。
- Windows / Linux：复制内容后，通过快捷键或托盘菜单发送。

三端单次任务最多 2048 项文件/URI，文件夹含根目录最多 10 万项、路径合计最多 32 MiB。文件与文本独立排队，共用 32 个目标与 128 MiB 负载预算；任务绑定账号、核心会话和目标。多目标仅准备一份必要的归档或暂存结果，单目标优先流式传输。Windows 收件目录须支持写入和 Zone.Identifier 安全标记。接收任务按账号档案及稳定文件 ID 记录，已持久化发布但确认失败的文件会只重试确认，不重复生成副本或删除新同名文件。无法确认本地发布结果时保留源文件并提示核对。

Android 在系统页检查核心更新。新版发布满 6 小时后可确认安装，更新期间服务可能重启。

## 共享文件夹（Taildrive）

连接 Tailscale 并获得访问权限后，通过 WebDAV 地址 `http://100.100.100.100:8080/` 访问共享。

- Android：使用支持 WebDAV 的客户端访问共享。推荐使用 [Material Files](https://github.com/zhanghai/MaterialFiles) 访问共享文件，[Next Player](https://github.com/anilbeesetti/NextPlayer)播放视频。
- Windows / Linux：支持发布本机共享文件夹、复制 WebDAV 地址，并在兼容 WebDAV 的客户端中访问共享；TailNova 不提供网络驱动器映射或挂载。

## 绕行规则

在「网络 → 绕行规则」逐条创建、编辑、启停或删除当前本机账号档案的规则。支持 IPv4/IPv6 地址及规范 CIDR、名称、出口接口（指定接口名或显式选择 system）、可选本机网络条件以及核心运行时/仅使用出口节点时的生效条件。Android、Linux 还支持全部协议、TCP、UDP、TCP+UDP、ICMP/ICMPv6 及单个端口、端口列表和端口范围；Windows 仅匹配目的地址，不假装支持端口分流。

最长目标前缀优先，其次为具体协议和更窄的端口范围；无法确定优先级的重叠规则会被拒绝。受管理员策略或受保护路由限制的规则保留配置并显示原因。Android/Linux 的特定 CGNAT 地址冲突例外要求显式接口、本机网络及有限 TCP/UDP 端口，不影响 MagicDNS 53。Windows 不允许绕过 Tailnet 地址。system 使用当前系统默认出口，未能确定时等待，不擅自选择其他网卡。本机网段条件约束实际选中的出口。规则已生效表示核心确认应用，不代表远端服务器已探测可达。详细规则格式见[开发指南](docs/DEVELOPMENT.md#模块配置)。

## 平台功能差异

- Android：由 Root 模块管理核心及后台服务，额外支持无线 ADB 设置。SSH 与 Web 客户端入口按所在核心的真实功能能力显示。
- Windows / Linux：核心独立运行，支持托盘后台收发及应用与核心独立更新。

三端均支持出口节点、出口节点局域网访问、子网路由、Tailscale DNS、阻止入站连接及核心更新。

## 鸣谢

- [tailscale/tailscale](https://github.com/tailscale/tailscale)：网络核心及 Taildrop、Taildrive 功能。
- [anasfanani/Magisk-Tailscaled](https://github.com/anasfanani/Magisk-Tailscaled)：Android Root 模块与核心移植基础。
- [paras-moharle/Tailscaled Reborn](https://github.com/paras-moharle/tailscaled-reborn)：Android 应用及模块代码基础。
- [zlib](https://zlib.net)：Windows / Linux 的 ZIP 压缩及 CRC32 校验支持。

## License

本项目采用 [BSD 3-Clause 许可证](https://github.com/AISYLE5/TailNova/blob/main/LICENSE) 发布。
