# Philot iOS macOS 打包工具包（v0.1.16）

本目录已基于 Philot 开源原生源码（`app/src/main/cpp`）完成苹果 iOS arm64 全套编译与打包适配，复制到 **macOS** 即可一键编译 `libPhilotMod.dylib` / `PhilotMod.framework`，并直接注入脱壳原版 `Phigros.ipa` 生成可在 iPhone / iPad 安装的成品 **`.ipa`**。

## 已针对苹果 Mac / iOS 完成的源码修复与补全

1. **补齐开源包缺失的 iOS 云登录与包名模块（`native/cloud_ios.mm`）**：
   - 原仓库删掉了 `cloud_ios.cpp`，在 Mac 上直接编译会报 `iosBundleId` / `iosCloudStart` / `iosCloudCancel` / `iosCloudForget` 四个链接缺失符号。
   - 本包已使用原生 `Foundation` (`NSURLSession`) + `CommonCrypto` (`HMAC-SHA1`) 完整实现 TapTap Device OAuth 登录与 LeanCloud `sessionToken` 持久化（与原版 `Cloud.java` 协议完全一致），改包名/免费 Apple ID 重签后游戏内仍可正常登录云存档。
2. **修复 Apple iPhoneOS SDK 头文件类型冲突（`native/platform.h`）**：
   - 修复 Darwin arm64 下 `uint64_t` (`unsigned long long`)、`off_t` (`long long`)、`mode_t` (`unsigned short`) 与 `<stdint.h>` / `<zlib.h>` 引入的 `<unistd.h>` 类型重定义冲突。
3. **修复 Darwin Socket 结构与 iOS 剪贴板（`native/online.cpp`）**：
   - 修复 iOS 下 `sockaddr` / `sockaddr_in` 缺少 `sa_len` / `sin_len` 导致的局域网联机 socket 异常，并补全基于 `UIPasteboard` 的 iOS 剪贴板读写。
4. **内置零依赖 Mach-O 64-bit 注入器（`tools/macho_inject.py`）**：
   - Mac 无需安装 Homebrew、`insert_dylib` 或 `optool`，直接纯 Python 3 注入 `LC_LOAD_DYLIB` 并自动校验脱壳状态（`cryptid`）与 `otool -L`。
5. **自动开启 iOS 文件共享**：
   - 打包 `.ipa` 时自动向 `Info.plist` 写入 `UIFileSharingEnabled=true` 和 `LSSupportsOpeningDocumentsInPlace=true`，确保游戏内「打开 Mod 文件夹」和苹果「文件」App 可正常访问日志与皮肤目录。

---

## 环境要求（macOS）

- macOS 13+（Apple Silicon M1/M2/M3/M4 或 Intel 均可，交叉编译目标固定为 iOS `arm64`）
- 安装 **Xcode**（App Store 免费下载，需要内置的 `iPhoneOS.sdk`；仅 Command Line Tools 不含 iOS SDK）
- 如终端提示找不到 `iPhoneOS SDK`，执行一次切换命令：
  ```bash
  sudo xcode-select -s /Applications/Xcode.app/Contents/Developer
  ```

---

## 快速使用（三种方式任选）

### 方式一：访达双击一键打包（最简单）

1. 将**脱壳后的原版 `Phigros.ipa`** 放进 `input/` 目录；
2. 双击 **`一键打包IPA.command`**；
   - 若首次双击提示“无法打开”或无权限，在终端执行一次：
     ```bash
     chmod +x 一键打包IPA.command mac_build_ipa.sh tools/*.sh tools/*.py
     ```
   - 如果没提前放 `input/`，也可以在终端提示时直接把 `Phigros.ipa` 拖进窗口按回车；直接按回车则只编译 `.dylib` 和 `.framework`。
3. 完成后会自动打开 `dist/` 目录，里面包含：
   - `dist/Phigros-xxx-Philot-v0.1.16.ipa`（已注入、已开文件共享、已 ad-hoc 签名的成品 `.ipa`）
   - `dist/libPhilotMod.dylib`（独立动态库）
   - `dist/PhilotMod.framework`（独立 Framework）

### 方式二：终端命令行打包（支持证书签名 / 改包名 / 仅编译 dylib）

```bash
# 1) 传入脱壳原版 Phigros.ipa，一键编译 + 注入 + 输出成品 .ipa（默认 ad-hoc 签名，适合巨魔直装或二次重签）
./mac_build_ipa.sh /path/to/Phigros.ipa

# 2) 仅编译动态库与 Framework（用于拖入 Sideloadly / 轻松签 / 全能签 / TrollFools 手动注入）
./mac_build_ipa.sh --dylib-only

# 3) 已编译过 dylib 后，复用缓存秒打包另一个 IPA
./mac_build_ipa.sh --skip-build /path/to/Phigros.ipa

# 4) 免费个人 Apple ID 重签场景（移除扩展 + 自定义包名，配合 Sideloadly / AltStore 安装）
./mac_build_ipa.sh /path/to/Phigros.ipa --strip-plugins --bundle-id com.yourname.phigros.philot

# 5) 使用 Mac 本机苹果开发者证书 + 描述文件直接完成正式签名
./mac_build_ipa.sh /path/to/Phigros.ipa \
  --sign "Apple Development: Your Name (TEAMID)" \
  --profile /path/to/embedded.mobileprovision
```

查看 Mac 本机可用签名证书命令：
```bash
security find-identity -v -p codesigning
```

### 方式三：Xcode 打开工程 或 GitHub Actions 云打包

- **Xcode GUI**：直接双击 `xcode/PhilotMod.xcodeproj`，选择目标设备 `Any iOS Device (arm64)`，按 `Cmd + B` 编译产出 `PhilotMod.framework`。
- **GitHub Actions（没有 Mac 时也能用）**：将本目录推送到 GitHub 私有仓库，在 Actions 中运行 `Build Philot iOS Dylib & IPA (macOS)`（可选填脱壳 `Phigros.ipa` 直链），苹果云端 runner 会自动产出可供下载的 `.dylib`、`.framework` 与 `.ipa`。

---

## 安装到 iPhone / iPad

- **TrollStore（巨魔商店）**：直接把 `dist/*.ipa` 隔空投送或导入巨魔安装即可，**保留原版包名**，官方 TapTap 登录与云存档直通。
- **非越狱自签（Sideloadly / AltStore / SideStore / 轻松签 / 爱思助手）**：
  - 可直接导入成品 `dist/*.ipa` 签名安装；
  - 或在签名工具中选择原版脱壳 `Phigros.ipa` 并附加注入 `dist/libPhilotMod.dylib`（记得勾选“文件共享 / File Sharing”）。
  - 自签改包名后，进入游戏点击账号登录会自动触发 Philot 的 TapTap 浏览器授权登录。

## 常见问题

1. **`WARNING: cryptid=1 (binary appears FairPlay-encrypted)`**：说明输入的 `Phigros.ipa` 是未脱壳的 App Store 加密包，注入后自签安装会闪退，请更换脱壳（砸壳）后的 `Phigros.ipa`。
2. **游戏内找不到 Philot 入口**：启动游戏后进入设置界面或选歌界面，查看「Philot 小助手」入口；运行日志位于「文件」App → 我的 iPhone/iPad → Phigros → `PhilotMod.log`。
