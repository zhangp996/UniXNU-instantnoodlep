# iOS 16.5（xnu-8796）GPU 用户态 addon 的 CI 构建

- **状态**：CI 链路打通。GitHub Actions 在 macOS 上产出可下载的 arm64、iOS 16.5
  deployment target 的 `NativeAdrenoMetal.bundle`。本轮只做 CI/构建，未刷机、未改
  系统版本，也没有把 metal2vulkan/Turnip 接进插件（仍是空 `MTLDevice` 骨架）。
- **分支**：`gpu-ios16-ci`，从 `ufs52b-dev` 拉出，只增加 CI 与插件骨架文件；
  `ufs52b-dev` 的已提交内容没有改动。
- **workflow**：`.github/workflows/gpu-addon-ios16.yml`
- **构建源**：`.github/addon/NativeAdrenoMetal.mm`（插件骨架）、
  `.github/addon/Info.plist`、`.github/addon/build.sh`（编译 + 4 KiB 页 ad-hoc 签名 +
  打包 + 自检，workflow 只负责调用与上传）。

## Run 与 artifact

| 项 | 值 |
| --- | --- |
| run | [49148633079](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49148633079)（`workflow_dispatch`，attempt 1，success） |
| job | [build · 16 s](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49148633079/job/151190124584) |
| 提交 | `951ec93bf1da8709d2ecba7a61ac4c4260019ddf` |
| artifact | `NativeAdrenoMetal.bundle-ios16.5-arm64`（id `16690793463`，zip 19 483 B，保留 14 天） |
| 取回 | `gh run download 49148633079 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal.bundle-ios16.5-arm64` |

同一个 workflow 在 push 本分支时也会跑：`gpu-ios16-ci` 的第一次 run
[49147569623](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49147569623)
（commit `c0d5bdc`）同样 success；那次的 dSYM 落在 bundle 里，已修正后重跑，
上表的 run 是修正后的产物。push 触发的 run 与 `gh workflow run` 的 run 同属
concurrency 组，后到的会取消先到的，因此以上表为准。

## Runner 与工具链

任务给的候选是 macos-13 / macos-14，两者都已从 GitHub hosted runner 退役
（`actions/runner-images` 当前只有 macOS 15/26 标签），所以按"有 iPhoneOS SDK"
这一条选定 `macos-15`，并在 job 里打印真实版本：

```
xcode:        Xcode 16.4 Build version 16F6
iphoneos sdk: 18.5
sdk path:     /Applications/Xcode_16.4.app/.../iPhoneOS18.5.sdk
compile:      arm64-apple-ios16.5
```

iOS 16.5 不是靠 SDK 版本钉住的：`-target arm64-apple-ios16.5` 把
`LC_BUILD_VERSION` 的 `minos` 设为 16.5（`sdk` 记 runner 的 18.5），所以插件按
16.5 ABI 链接，用到的都是 16.5 之前的 API。JSON 里 `iphoneos_sdk` 也如实记录
18.5，没有假称 16.5 SDK。

## bundle 结构（artifact 内实测）

```
NativeAdrenoMetal.bundle/
├── NativeAdrenoMetal                103 280 B  Mach-O 64-bit bundle arm64
├── Info.plist                         1 033 B
└── _CodeSignature/CodeResources       1 798 B
```

bundle 只有这三项（build.sh 用 `ls -A` 断言 3 项）；dSYM 放在 bundle 外
（`build/NativeAdrenoMetal.dSYM`），不作为插件内容。artifact 里另有
`build/NativeAdrenoMetal-ios16.5-arm64.tar.gz`、`build.log`、
`build/addon-manifest.json`、`build/sha256.txt`、`build/bundle-tree.txt`、
`build/codesign.txt`、`build/nm.txt`、`build/otool-l.txt`。

## 产物验证

- 架构：`file` 输出 `Mach-O 64-bit bundle arm64`；工位上直接读 Mach-O 头
  `cf fa ed fe` → magic `0xfeedfacf`（MH_MAGIC_64）、cputype `0x0100000c`
  （CPU_TYPE_ARM64）、filetype `8`（MH_BUNDLE）。
- 版本：`otool -l` 的 `LC_BUILD_VERSION` 为 `platform 2`（iOS）、`minos 16.5`、
  `sdk 18.5`；`codesign -dv` 的 `VersionMin=1049856`（16.5）、`VersionSDK=1180928`
  （18.5）互相印证。
- 签名：ad-hoc（`flags=0x2(adhoc)`、`Signature=adhoc`、`TeamIdentifier=not set`），
  `Page size=4096`，`codesign --verify --strict` 通过（"satisfies its Designated
  Requirement"），`Identifier=org.blu-sharky.NativeAdrenoMetal`，
  `CDHash=b20477f11bf2c87bc7078cc5f0c52bcb54d197a2`。
- Info.plist 关键项（`plutil -lint` 通过，13 项）：
  `MetalPluginName = NativeAdrenoMetal`、
  `MetalPluginClassName = NativeAdrenoMetalDevice`、
  `NSPrincipalClass = NativeAdrenoMetalDevice`、
  `CFBundleExecutable = NativeAdrenoMetal`、`CFBundlePackageType = BNDL`、
  `MinimumOSVersion = 16.5`、`CFBundleSupportedPlatforms = [iPhoneOS]`。
- 符号（`nm -gU`）：`T _NativeAdrenoMetalPluginKind`、
  `S _OBJC_CLASS_$_NativeAdrenoMetalDevice`、
  `S _OBJC_METACLASS_$_NativeAdrenoMetalDevice`。
- 哈希（CI 侧与下载后本地复算一致）：

```
605f3de6a9b2f35bb8d4b78a3f24c94ea8e613fb3a0831d6568bce4e23023b99  NativeAdrenoMetal.bundle/NativeAdrenoMetal
c0c943026bfaf9fdb49fed03320a3ea31892741828d785f16517015c8f6ec94e  NativeAdrenoMetal.bundle/Info.plist
31e9ee0913418e08afec916c7ca24185004aae95196f7fa24417f43617299f66  NativeAdrenoMetal-ios16.5-arm64.tar.gz
```

## 插件骨架做了什么

运行时发现路径与原厂一致（`package/GpuProbe.cpp` 已经设置内核属性，
`drivers/Adreno650/NativeAdrenoAccelerator.cpp` 的注释写明了同一条路径）：

```
IOServiceMatching("IOAcceleratorES")
  -> accelerator property MetalPluginName = "NativeAdrenoMetal"
  -> /System/Library/Extensions/NativeAdrenoMetal.bundle
  -> Info.plist MetalPluginClassName -> [[cls alloc] initWithAcceleratorPort:port]
```

插件按这个契约实现：`@interface NativeAdrenoMetalDevice : _MTLDevice`（`_MTLDevice`
只按原名前置声明，不依赖私有 SDK 头），`+load` 里 dlopen Metal.framework 并打一行
日志，`-initWithAcceleratorPort:` 打日志后返回 nil，于是原厂软件渲染继续，不会注册
半成品设备。Metal.framework 仍被 `-framework Metal` 链接，为后续实现
`MTLDevice` 方法留位。

## 已知边界

- 只构建 arm64。iOS 16.5 设备上 backboardd/CARenderServer 是 arm64e 进程，
  arm64 插件能否被 arm64e 进程加载尚未验证；参考实现 iOS 17 用 arm64、iOS 27 用
  arm64e，后续需要补一遍 `-target arm64e-apple-ios16.5` 并各自签名。
- 本 bundle 还没进镜像：要经 addon 挂载到
  `/System/Library/Extensions/NativeAdrenoMetal.bundle` 才会被原厂发现。
- 仓库的 `Device documentation` 检查在本分支失败，但它在 `ufs52b-dev` 上同样失败，
  与本次改动无关；`gpu-addon-ios16` 自身的 run 是 success。

## 下一步

1. 把 `-initWithAcceleratorPort:` 的骨架换成真正的设备：`MTLDevice` 方法接到
   metal2vulkan 前端（参考 `drivers/AdrenoMetal/NativeBridgeMetalFrontend.mm`、
   `OfflineMetalAccelerator`），内核侧走本仓已有的
   `drivers/Adreno650/NativeAdrenoUserClient.h` 16 方法 ABI（Query/BoAlloc/BoMap/
   Submit/WaitFence…），port 由 accelerator 传入。
2. 把 `libvulkan_freedreno.dylib`（Turnip）和 metal2vulkan 运行时放进 bundle，先各自
   4 KiB 页 ad-hoc 签名、再签 bundle（参考 `build-adreno-metal-plugin.py` 的顺序）。
3. CI 增加 arm64e 变体与 `make-gpu-addon.py --publish build/gpuaddon.bin` 的
   addon 打包，产物为 `addons/NativeAdrenoMetal.bundle`，payload 用 `--gpu-addon` 和
   `--owner-trust-cache` 带上；启动参数 `gpu-addon=1`。
4. 插件实现完成后按 profile 核对 sandbox、user client 与 trust-cache 集成；先在
   插件里保留 stage-1 语义（`NativeAdrenoMetal.publish` / `.clients` 控制启用范围），
   再逐步放进 backboardd 验证。
