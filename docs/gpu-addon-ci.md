# iOS 16.5（xnu-8796）GPU 用户态 addon：CI、ABI 与 payload 产物

- **状态**：CI 全绿。骨架插件链路：run [49160560144](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49160560144)；
  **真实插件/Turnip**：run [49175560325](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49175560325)
  用官方 UniXNU 配方把 Turnip 交叉编译到 iOS 16.5，`libvulkan_freedreno.dylib`
  已签名并打进 arm64 bundle（详见“真实插件与 Turnip”一节）。
  一次运行产出：arm64 与 arm64e 两个 `NativeAdrenoMetal.bundle`、一个带 daemon
  entitlements 的 arm64 `in2020-gputest` 探测程序、三份 launchd plist，并打成 payload
  可直接消费的 `NativeAdrenoMetal-gpuaddon-ios16.5.tar.gz`（manifest.json 里三者
  cdhash/sha256/arch 齐全，含 entitlements 与三份 plist 全文）。gputest 仍把
  stdout/stderr dup2 到 `/dev/console`（USB CDC 串口控制台），plist 的
  StandardErrorPath 是 `/dev/null`。本轮不改内核、不刷机。
- **分支**：`gpu-ios16-ci`（基于 `ufs52b-dev`，主分支未动）。
- **文件**：
  - `.github/workflows/gpu-addon-ios16.yml`（build 矩阵 arm64/arm64e + gputest + package）
  - `.github/addon/NativeAdrenoMetalABI.h`（插件↔内核 ABI，ufs187 直接取用）
  - `.github/addon/NativeAdrenoMetal.mm`（插件入口、IOKit 探测、MTLDevice 骨架）
  - `.github/addon/Info.plist`（`MetalPluginClassName=NativeAdrenoMetalDevice`）
  - `.github/addon/build.sh`（单切片编译 + 签名 + 打包）
  - `.github/addon/gputest/in2020-gputest.mm`（探测程序）、
    `in2020-gputest.entitlements`、`daemons/`（三份 launchd job）
  - `.github/addon/build-gputest.sh`（签名 + entitlements 回读校验 + 三 plist 校验）
  - `.github/addon/package-addon.py`（三件产物 → payload tar.gz + manifest）
  - `.github/addon/test-nil.sh`、`.github/addon/tests/nil_test.mm`（宿主 nil 自检）
  - `.github/workflows/gpu-real-ios16.yml`、`.github/gpu-real/build-turnip.sh`、
    `.github/gpu-real/package-real.py`（真实插件 + Turnip 构建/打包）

## Run、artifact 与下载命令

| 项 | 值 |
| --- | --- |
| run | [49160560144](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49160560144)（`push`，commit `457017c`，**success**） |
| payload artifact | **`NativeAdrenoMetal-gpuaddon-ios16.5`**（id `16695287518`，79 404 B） |
| 其它 artifact | `NativeAdrenoMetal.bundle-ios16.5-arm64`（id `16694634239`，72 935 B）<br>`NativeAdrenoMetal.bundle-ios16.5-arm64e`（id `16696165632`，73 275 B）<br>`in2020-gputest-ios16.5-arm64`（id `16694669352`，26 781 B） |

```sh
# payload 用这一个：两 bundle + gputest + 三份 plist + manifest.json
gh run download 49160560144 -R github.com/zhangp996/UniXNU-instantnoodlep \
  -n NativeAdrenoMetal-gpuaddon-ios16.5

# 单件（含 build log、dSYM、签名后的 entitlements、各自的 manifest）
gh run download 49160560144 -R github.com/zhangp996/UniXNU-instantnoodlep \
  -n in2020-gputest-ios16.5-arm64
```

## payload 包内容

```
NativeAdrenoMetal-gpuaddon-ios16.5.tar.gz       37 748 B
sha256 9a02c4a4d0a8d91663a0ade3b81cc48bdb85916403930e2143fbc0bf40b4c255
└── NativeAdrenoMetal-gpuaddon-ios16.5/         15 个文件
    ├── arm64/NativeAdrenoMetal.bundle/        Info.plist + NativeAdrenoMetal + _CodeSignature
    ├── arm64e/NativeAdrenoMetal.bundle/       同上（cpusubtype 0x80000002）
    ├── bin/in2020-gputest                     arm64 探测程序（89 568 B，带 entitlements）
    ├── daemons/org.blu-sharky.in2020-gputest.plist      自己的 launchd job
    ├── daemons/com.apple.iomfb_fdr_loader.plist         借用已有非关键 job 名
    ├── daemons/com.apple.bluetoothd.plist               借用已有非关键 job 名
    ├── manifest.json                          cdhash/sha256/arch/entitlements/三份 plist 全文
    ├── cdhashes.txt                           AMFI 用的 CDHash 清单（20 字节与 32 字节）
    ├── NativeAdrenoMetalABI.h                 插件↔内核 selector 0/1 约定
    ├── UNPACK.md                              解压、装载、校验说明
    └── SHA256SUMS                             以上所有文件的 sha256
```

`bin/` 不挂载，launchd 直接执行 `/private/var/ngpu/bin/in2020-gputest`；`daemons/`
整个目录对应 `/System/Library/LaunchDaemons`（addon mount 的映射，见
`patches/xnu/zzy-native-gpu-addon-mount.patch`）。三份 plist 跑同一个二进制，其中
`com.apple.iomfb_fdr_loader` 与 `com.apple.bluetoothd` 是**借用已有、非关键的
RunAtLoad job 名**，原因照抄官方脚本注释："launchd may enumerate the directory without
our overlay's new names, so the same job is also offered under the name of an existing,
non-essential RunAtLoad job"。若内核侧还要真蓝牙，删掉 `com.apple.bluetoothd.plist` 即可。

## entitlements（gputest）

`in2020-gputest.entitlements`（sha256 `2851ac7d…096a84a`）随 `codesign --entitlements`
写进二进制，构建时用 `codesign -d --entitlements :-` 回读并与源文件逐项比对：

```xml
<key>com.apple.private.security.no-container</key><true/>
<key>com.apple.security.iokit-user-client-class</key>
<array><string>AGXDeviceUserClient</string><string>IOAcceleratorES</string></array>
<key>com.apple.private.logging.admin</key><true/>
<key>com.apple.private.logging.diagnostic</key><true/>
<key>com.apple.private.logging.stream</key><true/>
```

CI 日志：`entitlements verified on the binary: com.apple.private.logging.admin,
com.apple.private.logging.diagnostic, com.apple.private.logging.stream,
com.apple.private.security.no-container, com.apple.security.iokit-user-client-class`；
`package-addon.py` 在打包前再做一次同样的回读比对，任何不一致都让 job 变红。

## 三份 launchd plist（内容）

| 文件 | 关键项 |
| --- | --- |
| `daemons/org.blu-sharky.in2020-gputest.plist` | Label `org.blu-sharky.in2020-gputest`；ProgramArguments `[/private/var/ngpu/bin/in2020-gputest]`；RunAtLoad=true；KeepAlive=false；ThrottleInterval=30；UserName=root；StandardErrorPath=`/dev/null` |
| `daemons/com.apple.iomfb_fdr_loader.plist` | Label `com.apple.iomfb_fdr_loader`；ProgramArguments 同上；RunAtLoad=true；KeepAlive=false；LimitLoadToSessionType=System；ProcessType=Interactive；StandardErrorPath=`/dev/null` |
| `daemons/com.apple.bluetoothd.plist` | Label `com.apple.bluetoothd`；ProgramArguments 同上；RunAtLoad=true；KeepAlive=false；ProcessType=Interactive；StandardErrorPath=`/dev/null` |

三份 plist 的 sha256 分别是 `93864bd8…9d13cdb9`、`70471cdf…babfc9243`、
`21b2a1dc…214cb7a23b`，manifest 里带全文（`gputest.daemon_plists[*].job`）。

`manifest.json` 的 `gputest` 段（节选）：

```json
{
  "architecture": "arm64",
  "binary": "bin/in2020-gputest",
  "program": "/private/var/ngpu/bin/in2020-gputest",
  "log": "/dev/console",
  "cdhash": "4877cab42cbbc1e7dbcd7e14fb552a709abeaa79",
  "cdhash_full": "4877cab42cbbc1e7dbcd7e14fb552a709abeaa79f3f29cd9c3cef27237ae62e0",
  "sha256": {"executable": "3a2767aa2158260a3eb235cc344a19d72e27eff6d0419753ba0dfa51bd3b01fe"},
  "executable_bytes": 89568, "minos": "16.5", "sdk": "18.5",
  "entitlements": {"file": "in2020-gputest.entitlements", "sha256": "2851ac7d…096a84a",
                   "keys": ["com.apple.private.logging.admin", "…diagnostic", "…stream",
                            "com.apple.private.security.no-container",
                            "com.apple.security.iokit-user-client-class"],
                   "iokit_user_client_class": ["AGXDeviceUserClient", "IOAcceleratorES"]},
  "daemon_plists": {"org.blu-sharky.in2020-gputest.plist": {…}, "com.apple.iomfb_fdr_loader.plist": {…},
                    "com.apple.bluetoothd.plist": {…}}
}
```

`cdhashes.txt`（AMFI 追加 trust 用）：

```
# entry  cdhash(20B, AMFI)  cdhash_full(32B sha256)
arm64    50ae0043c828e0125f8a84be8156539ba87c8381  50ae0043c828e0125f8a84be8156539ba87c838140eeae16d03715471e6cdf60
arm64e   d30a35c27f5ae147f9938dcc49be7bdfe3e8d724  d30a35c27f5ae147f9938dcc49be7bdfe3e8d72463e41df6b85a81f11887d794
gputest  4877cab42cbbc1e7dbcd7e14fb552a709abeaa79  4877cab42cbbc1e7dbcd7e14fb552a709abeaa79f3f29cd9c3cef27237ae62e0
```

> Apple 链接器不保证逐字节可复现：每次重建 bundle/gputest 的 cdhash 都会变。
> **payload 以随包 manifest.json / cdhashes.txt 为准**，不要从文档抄哈希。
> 内核侧本次要加的是 gputest 的 `4877cab4…`（以及换掉的 bundle `50ae0043…`/`d30a35c2…`）。

## 真实插件与 Turnip（gpu-real-ios16）

run [49175560325](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49175560325)
（commit `566d868`，job 2 min 41 s，**success**）在 macOS runner 上按官方 UniXNU 配方
把 Turnip 交叉编译成 iOS 16.5 的 `libvulkan_freedreno.dylib`，与两个插件 bundle 一起
打成“真实插件”payload。

| 项 | 值 |
| --- | --- |
| artifact | **`NativeAdrenoMetal-gpuaddon-ios16.5-real`**（id `16701817025`，9 997 377 B） |
| payload tar.gz | `NativeAdrenoMetal-gpuaddon-ios16.5-real.tar.gz`，3 308 534 B，sha256 `7beecfc3a3b6963d697b2cc1ef3db6bc2cd5504c584ea11af141da7dd809af5e` |
| Turnip dylib | 18 090 976 B，`Mach-O 64-bit dynamically linked shared library arm64`，`LC_BUILD_VERSION minos 16.5 / sdk 18.5`，cdhash `7ca930eb68b2e95b7dc79650f90e2a31c7bdabd6`，sha256 `d5b477129fc2f3db9ac4f839c6bfe80a72b67559a65662ffc63dc3db4f9b9e7b`，链接 IOKit/CoreGraphics/QuartzCore/Metal/libz/libSystem，install name `@rpath/libvulkan_freedreno.dylib` |
| arm64 bundle | cdhash `c06b5c2a808ac938be51e783bdbdd57bd4e6c214`，executable sha256 `1238d6eb94799f8cf48686edfdc80c440b2df0bf59f4183622c404d85d15b568`（内含 Turnip dylib，先签 dylib 再签 bundle） |
| arm64e bundle | cdhash `c757ba25606d590c4d67f07d3183aa4d63c22f20`，executable sha256 `3722b25ddafaa1265e030361d716bd57d46f29c29fee643b6d4e6a9e7c6d4ac0`（无 Turnip，原因见下） |
| 取回 | `gh run download 49175560325 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-gpuaddon-ios16.5-real` |

**配方与 pin（manifest/pins.json 与日志里都有）**

- UniXNU：`46e733132a52b16fb92f12802cfbe244814e6f2b`（`scripts/build-turnip-darwin.py`、
  `scripts/data/adreno-compiler-inputs.json`、`patches/mesa/*`）。
- Mesa：`85fda3b36405bcaea8bffc64aa4f2651dc90770d`（26.2.0-devel，tree pin
  `b72ff1eb2138026ed6aba524770899faabf7d7c8`），从 chromium 的 freedesktop 镜像按
  `--filter=blob:none` 取，sparse checkout 30 个目录 + `meson.build`/`meson.options`/
  `VERSION`/`src/meson.build`；`patches/mesa/*` **36/36** 按 pins 顺序应用。
- 工具链：Xcode 16.4（iPhoneOS SDK 18.5）、meson 1.12.1 + ninja（venv）、
  bison `/opt/homebrew/opt/bison/bin/bison`、glslang `/opt/homebrew/bin/glslangValidator`。
- 构建命令：`python3 unixnu/scripts/build-turnip-darwin-ios16.py --target ios`。
  官方 `--target ios` 的 triple 是 `arm64-apple-ios17.0`；**本设备是 iOS 16.5，所以把
  复制脚本里的 triple 改成 `arm64-apple-ios16.5`**（与官方的唯一差异，turnip.json 里记了
  `official_target_triple`）。`/zh/porting/gpu` 的流程（build-turnip-darwin
  `--target ios`、build-adreno-metal-plugin、make-gpu-addon）依然适用，这里只跑
  Turnip 那一步，插件仍用本仓源码。
- 打包含义：dylib 以 4 KiB 页 ad-hoc 签名（`org.blu-sharky.turnip`），放进
  `arm64/NativeAdrenoMetal.bundle/libvulkan_freedreno.dylib` 后再签 bundle，顺序与参考
  `build-adreno-metal-plugin.py` 一致；arm64e bundle 不带 Turnip，因为这次只构建了
  arm64 切片（要做 arm64e 版就把 triple 改成 `arm64e-apple-ios16.5` 再跑一次）。

**还没做的（明确列出，不是伪造）**

- `metal2vulkan` 桥没有构建：pin 是 `https://github.com/UniXNU/metal2vulkan`
  @ `87a869f7fc4b73265d4812c40d8cccb6a83c7b17`，它是 Rust crate，需要 rustup 的
  `aarch64-apple-ios` 目标与交叉编译；更关键的是本仓插件源码目前还不调用桥，所以即使
  编出来也没有链接点。manifest 的 `metal2vulkan` 段记录了 repo/commit 与
  `status: not-built`。
- 插件源码仍是“打开 IOAcceleratorES + selector 0/1 + MTLDevice 骨架”，没有把
  MTLDevice 方法接到 Turnip/m2v；本次只证明 Turnip 能在 CI 里为 iOS 16.5 构建、签名、
  打包，并且 cdhash/sha256 可查。
- Turnip 只跑构建，不上机；`-Dtu-darwin-abi-dir` 用的是 Adreno740 的
  `NativeAdrenoABI.h`，只在用户态编译期使用，不涉及内核改动。

## in2020-gputest

- 二进制：arm64、`MH_EXECUTE`、`LC_BUILD_VERSION minos 16.5 / sdk 18.5`、
  带 entitlements 的 ad-hoc 签名（`Page size=4096`、`Info.plist=not bound`），链接
  Foundation + Metal。
- 输出：`main` 一开始 `open("/dev/console", O_WRONLY|O_NOCTTY)` 并 dup2 到
  stdout/stderr，`setvbuf(_IONBF)`；plist 只把 stderr 指到 `/dev/null`，实际输出仍直接
  进 USB CDC 串口控制台。open 失败时打印 `console=inherited (open failed)` 与 errno。
- 跑法：launchd 按三份 plist 之一执行 `/private/var/ngpu/bin/in2020-gputest`；手动执行
  同一条命令也能在串口看到同样输出。
- 它做什么：`MTLCreateSystemDefaultDevice()`（**这一步触发插件发现**）→ 打印 device 的
  class/name/registryID/`conformsToProtocol(MTLDevice)`/Apple6/Apple7/Common1/Common2 →
  `MTLCopyAllDevices()`（iOS 上打印 not available）→ `[device newCommandQueue]` →
  用 MSL 源码 `newLibraryWithSource:options:error:` → `newFunctionWithName:` →
  `newComputePipelineStateWithFunction:error:`。
- 输出格式：每行前缀 `[in2020-gputest] `，最后一行固定 `[in2020-gputest] done rc=N`：

```
[in2020-gputest] start pid=123 uid=0 console=/dev/console
[in2020-gputest] MTLCreateSystemDefaultDevice: device
[in2020-gputest]   class: NativeAdrenoMetalDevice
[in2020-gputest]   name: IN2020 A650
[in2020-gputest]   registryID: 0x1a6500001
[in2020-gputest]   conformsToProtocol(MTLDevice): yes
[in2020-gputest]   supportsFamily Apple6   = yes
[in2020-gputest] MTLCopyAllDevices: not available on iOS (macOS only)
[in2020-gputest] newCommandQueue: nil
[in2020-gputest] newLibraryWithSource: nil
[in2020-gputest]   error: newLibraryWithSource: IN2020 A650 device is a CI skeleton ...
[in2020-gputest] done rc=0
```

## 单切片证据（本 run）

| 项 | arm64 | arm64e | gputest |
| --- | --- | --- | --- |
| 二进制 | 109 888 B | 109 888 B | 89 568 B |
| CDHash | `50ae0043c828e0125f8a84be8156539ba87c8381` | `d30a35c27f5ae147f9938dcc49be7bdfe3e8d724` | `4877cab42cbbc1e7dbcd7e14fb552a709abeaa79` |
| 二进制 sha256 | `d174fb09c750cb1f8672863ded7192fe820b842d412cb58769e15054488a6d67` | `41bbc77047bdf6f7ac8cedc51dbc6cbe689c3c84114a84d5ba4917f83137bf11` | `3a2767aa2158260a3eb235cc344a19d72e27eff6d0419753ba0dfa51bd3b01fe` |

bundle 的 `LC_BUILD_VERSION` 为 platform 2（iOS）、minos 16.5、sdk 18.5，`codesign`
是 ad-hoc + `Page size=4096`；Info.plist 的 `MetalPluginName=NativeAdrenoMetal`、
`MetalPluginClassName=NSPrincipalClass=NativeAdrenoMetalDevice`。

## 插件侧调用 ABI（与内核 worker ufs187 同一约定）

头文件 `.github/addon/NativeAdrenoMetalABI.h`（纯 C，内核服务可直接 include；payload
包里也带一份）：

```c
#define NAM_ABI_VERSION        1u
#define NAM_ABI_REPLY_SIZE     32u
#define NAM_SELECTOR_VERSION       0u   /* 读 ABI 版本 */
#define NAM_SELECTOR_CAPABILITIES  1u   /* 读能力位 */

typedef struct {
    uint32_t abi_version;   /* 内核实现的 NAM_ABI_VERSION */
    uint32_t struct_size;   /* 内核看到的 sizeof(nam_abi_reply) */
    uint64_t capabilities;  /* NAM_CAP_* 位图；selector 0 填 0 */
    uint64_t reserved[2];
} nam_abi_reply;            /* 32 字节 */
```

| selector | 用途 | 输入 | 首选输出 | 失败语义 |
| --- | --- | --- | --- | --- |
| 0 | ABI 版本 | 空（也接受 8 字节 `{u32 struct_size; u32 abi_version;}`） | 32 字节 `nam_abi_reply`，`abi_version≠0` | 插件打印 kr/原因并返回 nil |
| 1 | 能力位 | 同上 | 32 字节 `nam_abi_reply`，读 `capabilities` | 同上 |

能力位：bit0 `NAM_CAP_DEVICE`（插件今天唯一必需项）、bit1 `NAM_CAP_BO_ALLOC`、
bit2 `NAM_CAP_BO_MAP`、bit3 `NAM_CAP_SUBMIT`、bit4 `NAM_CAP_FENCE`、bit5 `NAM_CAP_QUEUE`。

打开约定：优先 `IOServiceOpen(port, mach_task_self(), 0, &conn)`，失败再试 `type 0x4147`；
再退回 `IOServiceMatching("IOAcceleratorES")` 里 `MetalPluginName=="NativeAdrenoMetal"`
的候选（唯一无属性候选会带警告试一次）；设备对象持有 `io_connect_t`，`-dealloc` 关闭。
插件先按 32 字节结构输出调用，不匹配时依次退到 8/4 字节结构输出、8 字节输入和
`IOConnectCallScalarMethod`，日志写明命中形状。

## 无服务时返回 nil 的证据（宿主自检）

CI 在 macOS runner 上用 `-DNAM_HOST_TEST` 把插件源码编成宿主二进制（`NSObject` 顶替
Metal 私有的 `_MTLDevice`），真实调用 IOKit；runner 上没有 `IOAcceleratorES` 服务，
`-initWithAcceleratorPort:` 必须返回 nil：

```
[NativeAdrenoMetal] load: Metal.framework=yes MTLCreateSystemDefaultDevice=yes IOKit=yes
running: initWithAcceleratorPort: with no IOAcceleratorES service
[NativeAdrenoMetal] probe: IOAcceleratorES enumeration ok (iterator=0)
[NativeAdrenoMetal] probe: 0 IOAcceleratorES candidate(s) without the property
[NativeAdrenoMetal] initWithAcceleratorPort:0 refused: no matching IOAcceleratorES service -> nil
[NativeAdrenoMetal] accelerator port 4660 did not open (IOServiceOpen(type 0x4147) kr=0x10000003); matching the service instead
[NativeAdrenoMetal] initWithAcceleratorPort:4660 refused: IOServiceOpen(type 0x4147) kr=0x10000003; no matching IOAcceleratorES service -> nil
PASS: initWithAcceleratorPort: returned nil for port 0 and 0x1234 with no IOAcceleratorES service
```

## MTLDevice 骨架覆盖面

`NativeAdrenoMetalDevice`（`_MTLDevice` 子类）：`name="IN2020 A650"`、
`registryID=0x1A6500001`、`isLowPower`/`hasUnifiedMemory`=YES、
`isHeadless`/`isRemovable`=NO、`supportsFamily:` 对 Apple1..Apple6（1001..1006）为 YES；
其余查询返回 NO/0；`newCommandQueue`、`newBufferWithLength:options:`、
`newTextureWithDescriptor:`、`newDefaultLibrary`、
`newLibraryWithSource:options:error:`、`newRenderPipelineStateWithDescriptor:error:`、
`newComputePipelineStateWithFunction:error:` 返回 nil（error 里带 `NativeAdrenoMetal`
domain 说明）。未实现的 selector 仍走原厂 unrecognized 路径，所以还不是产品插件。

## 已知边界

- **设备路径未在真机验证**：runner 没有内核服务；成功路径只经过编译和宿主自检。
- Turnip 是 arm64 切片、只构建未链接进插件；arm64e 切片暂缺，metal2vulkan 桥未构建
  （原因与 pin 见“真实插件与 Turnip”一节与 manifest.metal2vulkan）。
- gputest 是 arm64 `MH_EXECUTE`，需要内核侧把它的 CDHash（本 run `4877cab4…`）加进
  owner trust cache；entitlements 只是声明，是否被 AMFI/sandbox 接受仍取决于镜像的
  trust 与 sandbox 配置（若 sandbox grant 按进程名放行，`in2020-gputest` 要在名单里）。
- 借用 `com.apple.bluetoothd` 的 job 名会顶掉真蓝牙 daemon（参考实现里该板未用蓝牙）；
  需要真蓝牙时删掉这份 plist。
- `/dev/console` 写入需要 root；launchd 系统 daemon 默认 root。若 open 失败，程序打印
  errno 并保留 launchd 的 stdout/stderr。
- arm64e 切片按 `-target arm64e-apple-ios16.5` 构建，指针认证 ABI 用 clang 默认；
  16.5 用户态要 arm64 还是 arm64e 需设备验证。
- Apple 链接器非确定性：同源重建哈希会变，payload 以随包 manifest 为准。
- 仓库既有 `Device documentation` 检查在本分支和 `ufs52b-dev` 上同样失败，与本次无关；
  `gpu-addon-ios16` 自身 success。

## 下一步

1. 内核侧把 `manifest.json.gputest.cdhash`（本 run `4877cab42cbbc1e7dbcd7e14fb552a709abeaa79`）
   加进 owner trust cache，把 `bin/in2020-gputest` 放进 `/private/var/ngpu/bin`，三份
   plist 放进 `/private/var/ngpu/daemons`（映射到 `/System/Library/LaunchDaemons`），
   然后在串口控制台看 `[in2020-gputest]` 输出。
2. 如果 `MTLCreateSystemDefaultDevice: nil` 且没有任何 `[NativeAdrenoMetal]` 行，
   说明 Metal 根本没走到发现（accelerator 的 `MetalPluginName` 或 bundle 路径不对）；
   有 `[NativeAdrenoMetal]` 行则按它的 kr 定位 selector 0/1。
3. ufs187 落 selector 0/1（32 字节结构、`NAM_CAP_DEVICE`）后，gputest 应打印
   `device` + `class: NativeAdrenoMetalDevice`，随后 `newCommandQueue`/pipeline 的 nil
   才是骨架的正常答复。
4. 之后接 `NativeAdrenoUserClient` 后续 selector 与 metal2vulkan/Turnip；`libvulkan_freedreno.dylib`
   与运行时按参考顺序各自 4 KiB 页签名后再签 bundle。
5. 镜像侧 `make-gpu-addon.py --publish build/gpuaddon.bin` 生成
   `addons/NativeAdrenoMetal.bundle`，payload 带 `--gpu-addon` / `--owner-trust-cache`。
