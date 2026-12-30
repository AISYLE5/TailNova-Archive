# TailNova

[简体中文](../README.md) | English

Cross-platform file and text transfer and WebDAV sharing powered by Tailscale. Supports Android, Windows, and Linux with a built-in Tailscale core, eliminating the need to install the official client.

## Installation

Android requires a rooted ARM64 device running Android 8.0 or later. Install the module using Magisk or KernelSU Manager. Use the APK and module from the same release. If the lightweight installer cannot verify a matching core from the online feed, use the full module.

| File | Description |
| --- | --- |
| `TailNova-<version>-full.zip` | Full Android module, no additional downloads required |
| `TailNova-<version>.zip` | Lightweight Android module, requires an [online download](../feeds/android-core-update.json) |
| `TailNova-<version>.apk` | Standalone Android UI package, requires the module |
| `TailNova-<version>-amd64.exe` | Windows AMD64 (x86-64, common architecture) |
| `TailNova-<version>-arm64.exe` | Windows ARM64 |
| `TailNova-<version>-amd64.deb` | Linux AMD64 (x86-64, common architecture) |
| `TailNova-<version>-arm64.deb` | Linux ARM64 |

## File Transfer (Taildrop)

Files, images and folders use Taildrop and require an online target authorized by Taildrop, including other accounts explicitly permitted by tailnet policy. Text uses the encrypted tunnel directly and is limited to untagged Android, Windows and Linux peers of the same account using Tailnet IPv4 and advertising the current TailNova text protocol (no active discovery). The interface reports file and text capabilities separately; incoming files work while the screen is locked.

- Android: Send content from TailNova or share content to TailNova from other apps.
- Windows / Linux: Copy content and send it using a keyboard shortcut or the system tray menu.

All three platforms limit a batch to 2,048 paths or URIs. Windows and Linux also send folders, limiting each archive to 100,000 entries including the root and 32 MiB of combined paths. Independent file and text queues share a 32-recipient and 128 MiB payload budget. Each job is bound to the initiating account, core session and target; single-target files stream directly where possible and multiple targets reuse a shared preparation result. Windows requires a writable destination supporting Zone.Identifier. An inbox item has a stable, profile-bound identifier. After durable publication the client can safely retry acknowledgement of that exact item without creating duplicates or deleting a newer same-named file. If publication itself is uncertain, the source is preserved for review.

On Android, check for core updates on the System page. You can confirm installation six hours after publication. The service may restart during installation.

## Shared Folders (Taildrive)

After connecting to Tailscale and obtaining the required access permissions, shared folders can be accessed via the WebDAV URL `http://100.100.100.100:8080/`.

- Android: Access shared folders using a WebDAV-compatible client. [Material Files](https://github.com/zhanghai/MaterialFiles) is recommended for browsing shared files, and [Next Player](https://github.com/anilbeesetti/NextPlayer) for video playback.
- Windows / Linux: Publish local folders and copy the WebDAV address to access shared folders in a WebDAV-compatible client. TailNova does not mount or map network drives.

## Bypass Rules

Create, edit, individually enable/disable or delete rules for the active local profile under Network → Bypass rules. Rules support IPv4/IPv6 addresses and canonical CIDRs, a name, an explicit interface or system routing, an optional local-network condition, and activation while the core runs or only while using an exit node. Android and Linux also support all traffic, TCP, UDP, TCP + UDP, ICMP/ICMPv6, individual ports, port lists and ranges. Windows supports destination-address matching only.

Longest destination prefix takes priority, followed by specific protocols and narrower port ranges; ambiguous overlapping rules are rejected. Rules restricted by management policy or protected routes remain configured and show the reason. Android/Linux permit narrow CGNAT exceptions only with an explicit interface, local network and finite TCP/UDP ports, while retaining MagicDNS port 53. Windows does not bypass Tailnet addresses. System routing uses the actual system egress and waits if it cannot be determined safely. A local network condition applies to the selected egress. Active means the core has confirmed application, not that a remote server has been probed.

## Platform-Specific Features

- Android: The core and background services are managed by the root module, with additional support for Tailscale SSH, wireless ADB, and web client settings.
- Windows / Linux: The core runs independently, with support for background transfers via the system tray and separate updates for the application and core.

All three platforms support exit nodes, exit node LAN access, subnet routing, Tailscale DNS, blocking incoming connections, and core updates.

## Credits

- [tailscale/tailscale](https://github.com/tailscale/tailscale): Networking core and Taildrop and Taildrive functionality.
- [anasfanani/Magisk-Tailscaled](https://github.com/anasfanani/Magisk-Tailscaled): Foundation for the Android root module and core port.
- [paras-moharle/Tailscaled Reborn](https://github.com/paras-moharle/tailscaled-reborn): Code foundation for the Android application and module.
- [zlib](https://zlib.net): ZIP compression and CRC32 checksum support on Windows and Linux.

## License

This project is released under the [BSD 3-Clause License](https://github.com/AISYLE5/TailNova/blob/main/LICENSE).