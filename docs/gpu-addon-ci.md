# iOS 16.5（xnu-8796）GPU 用户态 addon：CI、ABI 与 payload 产物

- **状态**：CI 全绿。骨架插件链路：run [49160560144](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49160560144)；
  **真实插件**：run [49238007879](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49238007879)
  用官方 UniXNU 配方把 Turnip 交叉编译到 iOS 16.5（arm64 + arm64e 两切片）、把
  metal2vulkan 桥编译成静态库并链接进 arm64 插件；两架构 bundle 各自内嵌 Turnip dylib，
  manifest 无缺失项（详见“真实插件”一节）。
  **解锁 helper**：`in2020-unlock`（SpringBoardServices 锁屏解锁请求，照 odin 配方）已随
  两个 payload 的 `bin/` + `daemons/` 交付，cdhash/sha256 进 manifest（见“in2020-unlock”一节）。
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
    `.github/gpu-real/build-m2v.sh`、`.github/gpu-real/build-bundles.sh`、
    `.github/gpu-real/package-real.py`（真实插件 + Turnip + metal2vulkan 构建/打包）
  - `.github/addon/gputest/in2020-unlock.mm`、`daemons/org.blu-sharky.in2020-unlock.plist`、
    `.github/addon/build-unlock.sh`（SpringBoard 解锁请求 helper）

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

## 真实插件（gpu-real-ios16）

run [49238007879](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49238007879)
（commit `087fed3`，job 16 min 35 s，**success**）一次构建出：

1. **Turnip**（官方 UniXNU 配方，Mesa pin + 36 个 `patches/mesa` 补丁），arm64 与
   arm64e 两个切片，`LC_BUILD_VERSION minos 16.5 / sdk 18.5`；
2. **metal2vulkan 桥**（官方 `build-adreno-metal-bridge.py`：Rust 1.98.0 +
   `aarch64-apple-ios`、pinned translator、`llvm-as`）→ `libadreno_metal_bridge.a`，
   并链接进 arm64 插件（`-DNAM_M2V_STATIC` 强引用 `nmb_selftest`）；
3. 两个插件 bundle（arm64 内含桥 + Turnip，arm64e 内含 Turnip），插件在 device 创建时
   `dlopen` Turnip、调用桥的 `nmb_selftest` 并打印 stage/message，`newCommandQueue` /
   `commandBuffer` / `commit` 走骨架路径（gputest 会提交一个空 command buffer）；
4. `bin/in2020-unlock` + `daemons/org.blu-sharky.in2020-unlock.plist`（见下一节）。

| 项 | 值 |
| --- | --- |
| run | [49238007879](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49238007879)（commit `087fed3`） |
| artifact | **`NativeAdrenoMetal-gpuaddon-ios16.5-real`**（id `16729461377`，135 668 732 B） |
| payload tar.gz | 46 441 381 B，sha256 `2fcdbe1abf3d3505b8b82002759b0d34f816277af36b8c1344f1bb8422b99651` |
| Turnip arm64 | cdhash `85caa9c0611cb71f2435e23168c0088885806c72`，sha256 `0b7988ca3b18e10a00838dc84c762805ae2219a0dda35c0f10fe9b6f166d99c1`，18 090 976 B，minos 16.5 |
| Turnip arm64e | cdhash `9a927df93001161beba55f15464c1c9d61953b9c`，sha256 `343818d84f79aa03d6fc0194541de11ec6585ac98a9e444c634a4b872c83fb93`，18 223 472 B，minos 16.5 |
| metal2vulkan | `addons/libadreno_metal_bridge.a`，sha256 `f91dfb359faa31a6d9c66168cacc5f4a0d76159e0afbaafdcbe431cc594eacc0`，130 783 488 B，`linked_into_plugin.status=linked` |
| arm64 bundle | 内含 `libvulkan_freedreno.dylib`；executable 13 347 408 B（桥已链入），cdhash `273d077a06125604e6bd70dbb36c3db003647584`，sha256 `ca097f921411f179d1cef38d18be199f3d1fc3b68d31ce43e17fb33333361d7b` |
| arm64e bundle | 内含 `libvulkan_freedreno.dylib`；cdhash `fb8b2ce6650ceb02ec5a2717f2aeffe37de97686`，sha256 `744e3f5931770a4f761b3e07ea6d42c00db5a2fcdb2de865b99a697de2de8f13` |
| unlock | `bin/in2020-unlock` cdhash `ff2b3aa3255c9d4ef7c8cbd75095c4b959135f11`，sha256 `e63c4f7b80df5f25078eda7ecee2b1fd8c8b061dc118a91dfb80af52f4ef6a13`，70 352 B，minos 16.5 |
| manifest 状态 | `turnip.built_slices=[arm64, arm64e]`、`metal2vulkan.status=built`、`missing=[]` |
| 取回 | `gh run download 49238007879 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-gpuaddon-ios16.5-real` |

**pin 与工具链**（`pins.json`/`turnip.json`/`m2v.json` 里都有）：

- UniXNU `46e733132a52b16fb92f12802cfbe244814e6f2b`；AdrenoMetal 子模块
  `bfb49d4e7230e03898a51dea0d51c2ba79e69645`。
- Mesa `85fda3b36405bcaea8bffc64aa4f2651dc90770d`（26.2.0-devel，tree pin
  `b72ff1eb2138026ed6aba524770899faabf7d7c8`），36/36 补丁；arm64 与 arm64e 都用
  `--target ios` 配方，triple 分别重定向为 `arm64-apple-ios16.5`、`arm64e-apple-ios16.5`
  （官方 `--target ios` 只给 arm64-apple-ios17.0，这是唯一偏差）。
- metal2vulkan：`https://github.com/UniXNU/metal2vulkan` @ `87a869f7fc4b73265d4812c40d8cccb6a83c7b17`，
  Rust `1.98.0`（cargo 1.98.0）、target `aarch64-apple-ios`、`llvm-as`
  `/opt/homebrew/opt/llvm/bin/llvm-as`；部署目标从官方 17.0 重定向到 16.5。
- 构建命令：`python3 scripts/build-turnip-darwin-<arch>.py --target ios`、
  `python3 scripts/build-adreno-metal-bridge-ios16.py --target ios`。

**插件侧**：`NativeAdrenoMetal.mm` 在 device 创建成功后
`dlopen("<bundle>/libvulkan_freedreno.dylib")`，桥链入时调用 `nmb_selftest(loader,
"/tmp/in2020-m2v-cache", …)` 并打印 `ret/stage/.../message`；`newCommandQueue` 返回骨架
queue，其 `commandBuffer` 的 `commit` 记录 `turnip=loaded/missing`、`bridge=linked/missing`
（不静默失败）；gputest 追加了 `commandBuffer`/`commit` 一行输出。

## in2020-unlock（SpringBoard 锁屏解锁请求）

照 chenmingjie1/UniXNU-odin `host-input/host_ui_unlock.c` 的流程，把 16.5 的
SpringBoard 锁屏请求做成一个有限次数、可超时的 daemon：

- `dlopen("/System/Library/PrivateFrameworks/SpringBoardServices.framework/SpringBoardServices")`，
  `objc_getClass("SBSLockScreenService")` / `("SBSUnlockOptions")`，
  `class_getInstanceMethod(service, @selector(requestPasscodeUnlockUIWithOptions:withCompletion:))`
  存在才继续；alloc/init 两个对象后**只调用一次**，completion 里打印
  `completion success=<0/1>` 并 `exit(success ? 0 : 3)`；
- 300 s watchdog（`dispatch_after`）在无回调时打印 timeout 并 `exit(3)`；
- 启动时用 dlsym 的 `proc_listallpids`/`proc_name` 打印 SpringBoard 是否存活/首 pid，
  并打印 UI 提示：success 只代表请求被接受，不代表已解锁桌面；
- 输出走 `/dev/console`（USB CDC 串口控制台），每行前缀 `[in2020-unlock]`，plist 的
  `StandardErrorPath=/dev/null`；退出码 0=success、2=类/方法或 dlopen 缺失、3=失败/超时、
  4=初始化失败。

| 项 | 值 |
| --- | --- |
| plist | `daemons/org.blu-sharky.in2020-unlock.plist`（497 B，sha256 `827dc4e59f44755dfe8cd84f565c103e8a34b5bac4d60d7c72a17649e8ec4fb0`）：Label `org.blu-sharky.in2020-unlock`、ProgramArguments `[/private/var/ngpu/bin/in2020-unlock]`、RunAtLoad=true、ThrottleInterval=30、StandardErrorPath=`/dev/null` |
| 真实插件 payload | run [49238007879](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49238007879) artifact `NativeAdrenoMetal-gpuaddon-ios16.5-real`（id `16729461377`）里 `bin/in2020-unlock` cdhash `ff2b3aa3255c9d4ef7c8cbd75095c4b959135f11`、sha256 `e63c4f7b…f4ef6a13`、70 352 B、minos 16.5；`manifest.unlock` 有 cdhash/sha256/plist |
| 骨架 payload | run [49233510548](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49233510548) artifact `NativeAdrenoMetal-gpuaddon-ios16.5`（id `16726277398`）里同名文件 cdhash `9d03984c8fb682430d97254adf3e7ec962a4ac81`、sha256 `bbe6b952ab7f00fefffe7dafe6520db6f96b9f73c88974be71e829281d54b155` |
| 取回（骨架） | `gh run download 49233510548 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-gpuaddon-ios16.5` |

**注意**：Apple ld64 对同源重建不保证逐字节一致，所以同一份 `in2020-unlock` 在两个 run 里
CDHash 不同（`ff2b3aa3…` / `9d03984c…`）是正常的；trust cache 用哪份就以那个 artifact 的
`manifest.json` 为准。SpringBoardServices 是私有框架，daemon 以 root 运行，能否调用还取决于
镜像的 sandbox/trust 配置；CI 只做构建、签名与打包，真实解锁效果需上机验证。

## backboardd 注入（gpu-bbd-ios16）

不改 DYLD_INSERT/csops，用受信任的 backboardd 副本：在 Mach-O header padding 里加一条
`LC_LOAD_DYLIB /private/var/ngpu/lib/libhackios-gl.dylib`，保留原 entitlements 重签
ad-hoc 后交 owner trust（CI 只产二进制与 manifest，不上机）。

- 输入：原版 iOS 16.5 backboardd 已提交为 `.github/assets/backboardd.bin`
  （1 182 960 B，sha256 `da77a01993eed9ec288ead323bb93d442f1fdb06ee185cae778274e34a3b96ab`）。
- `.github/bbd/inject_dylib.py`：校验 `MH_MAGIC_64`/arm64/`MH_EXECUTE`，遍历 63 条 load
  commands 并找首段 section offset（8336），在原 header padding（552 B，全 0）的
  `32+sizeofcmds = 7784` 处追加 72 字节 `LC_LOAD_DYLIB`（24 + 41 字节路径 + NUL 对齐 8），
  只改 `ncmds 63→64`、`sizeofcmds 7752→7824`，文件大小与所有既有 offset 不变；padding
  不够或非 0 会直接报错，不覆盖数据。
- `.github/bbd/sign_bbd.py`：`codesign -d --entitlements :-` 从原版导出 74 个 keys
  （`entitlements.xml` 6434 B，sha256 `b041e3d466d21770640bbab43832c96ddd4425566c294ea96f4bd8aa382db36b`），
  然后 `codesign --force --sign - --pagesize 4096 --identifier com.apple.backboardd
  --timestamp=none --entitlements entitlements.xml`；`codesign --verify --strict` 通过，
  `codesign -d --entitlements :-` 回读 74 keys 与输入逐项相等。带 entitlements 被拒时脚本会
  恢复未签名副本并改签无 entitlements 版本、把错误写进 `sign.json`/README（本 run 未触发）。
- `.github/workflows/gpu-bbd-ios16.yml`（原定 macos-15；arm64 池连续两次 15 分钟排队后被
  GitHub 取消，改用 `macos-15-intel`——codesign/otool 结果与宿主 CPU 无关）在 run
  [49331723977](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49331723977)
  （commit `a904a8f`，job 31 s，**success**）产出 artifact
  **`NativeAdrenoMetal-bbd-ios16.5`**（id `16779435199`，1 822 330 B，tar 445 008 B，
  sha256 `44778078a6bf3ed9a422e7f7bed262d0b3ea8a8dab0199930e8a81bab7e3a08d`），取回：
  `gh run download 49331723977 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-bbd-ios16.5`。

| 项 | 值 |
| --- | --- |
| 注入版 `backboardd` | 1 182 960 B，ad-hoc（`flags=0x2(adhoc)`，`pagesize 4096`），identifier `com.apple.backboardd`，entitlements `embedded`（74 keys，回读一致） |
| cdhash | `3bcea6170e01dd7f45b10540295ac5b7347305ff`（full `3bcea6170e01dd7f45b10540295ac5b7347305ff8a9cf0b260207f6457df3b6a`） |
| sha256 | `6ba897ebf2481b08e6d7d11bcea3c67357d297327cc306a2cb46d234edab6bfd` |
| `otool -hv` | `MH_MAGIC_64 ARM64 EXECUTE ncmds 64 sizeofcmds 7824 NOUNDEFS DYLDLINK TWOLEVEL PIE` |
| `otool -L` | 48 条依赖，含 `/private/var/ngpu/lib/libhackios-gl.dylib (compatibility version 0.0.0, current version 0.0.0)` |
| artifact 内容 | `backboardd`、`entitlements.xml`、`manifest.json`（cdhash/sha256/size/otool -L/注入与签名记录）、`cdhashes.txt`、`otool-L.txt`、`otool-hv.txt`、`codesign-dvvv.txt`、`inject-report.json`、`README.md`、`SHA256SUMS`；失败时含 `SIGNING-FAILED.md` 而不含二进制 |

**上机前提**：注入版要有与原版相同的信任（owner trust / trust cache），
`libhackios-gl.dylib` 与 `libOSMesa.8.dylib` 放 `/private/var/ngpu/lib/`（后者的
install_name 已按该路径）；bindfs/overlay 把 `/usr/libexec/backboardd` 换成它后重启
backboardd。CI 只验证注入、签名、`otool -L` 与 cdhash，未上机运行。

## 路径迁移到 /System/Library/Extensions（ufs269 后续，取代上面的 /private/var/ngpu/lib）

ufs269 查到实机原因：backboardd 加载 `libhackios-gl.dylib` 时 dyld 报
`file system sandbox blocked mmap() of /private/var/ngpu/lib/libhackios-gl.dylib`——backboardd
的沙盒读不了 `/private/var/ngpu/lib`，但能读 `/System/Library/Extensions`（我们已用 addon 的
`addons/` 目录 bindfs 挂载过去）。于是三处路径全部改到 `/System/Library/Extensions/`：

- `.github/bbd/inject_dylib.py` 默认路径、`gpu-bbd-ios16.yml` 的 `DYLIB_PATH`：
  `LC_LOAD_DYLIB /System/Library/Extensions/libhackios-gl.dylib`（注入偏移/cmdsize 不变：
  offset 7784、72 B、`ncmds 63→64`、`sizeofcmds 7752→7824`）；
- `.github/gles/build-gles.sh` 的 `INSTALL_PREFIX` 默认 `/System/Library/Extensions`：
  `libOSMesa.8.dylib` 的 install_name、`libhackios-gl.dylib` 的 install_name 以及它链接
  `libOSMesa` 的 `LC_LOAD_DYLIB` 都落在该路径（重新构建/链接，不是事后改字符串）；
- `gpu-gles-ios16.yml` 现在也注入并重签 backboardd（同一套 74 entitlements、4 KiB 页
  ad-hoc），`package-gles.py`（format 2，`kind=gles-real+bbd`）把两个库放 `addons/`
  （= `/System/Library/Extensions/`），backboardd 放 `backboardd/backboardd` +
  `entitlements.xml`，并校验每条 `install_name`/`otool -L` 路径，任一不符直接失败。

**结果（合并 artifact）**：run
[49369634839](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49369634839)
（commit `a5ae6c6`，`macos-15-intel`，job 18 min 41 s，**success**），artifact
**`NativeAdrenoMetal-gles-ios16.5`**（id `16800564061`，16 190 116 B，tar 5 140 858 B，
sha256 `4941d6a3a0f8d0c4c044a130c851a278fdb7318e3a771ab13ee90de00c8c4eea`），`missing=[]`。
取回：`gh run download 49369634839 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-gles-ios16.5`。

| 产物 | cdhash | sha256 | 路径 / otool -L |
| --- | --- | --- | --- |
| `addons/libOSMesa.8.dylib`（19 061 344 B，minos 16.5/sdk 18.5） | `4998da8e4689ff07e303232ccdcabe524c33cd70`（full `4998da8e4689ff07e303232ccdcabe524c33cd70a42d19816e6d023d7534f506`） | `726fc1b56e55f8cb6d85d14c63e5dcfdd76d1ab0d88aa6d19ce18ba45aea2181` | install_name `/System/Library/Extensions/libOSMesa.8.dylib`；`otool -L`: 自身、`/usr/lib/libz.1.dylib`、`/usr/lib/libSystem.B.dylib`、`IOKit`、`/usr/lib/libc++.1.dylib` |
| `addons/libhackios-gl.dylib`（624 224 B，minos 16.5/sdk 18.5） | `64cf2b843026474f5322a7bc9b74394601adbcaf`（full `64cf2b843026474f5322a7bc9b74394601adbcafff85904187c5bc54b4317af5`） | `b995229a3740f35235d3670aea15ab4e1aff32b0e843f20786a70b56f9bf790c` | install_name `/System/Library/Extensions/libhackios-gl.dylib`；`otool -L`: 自身、CoreFoundation、IOKit、IOSurface、`/usr/lib/libobjc.A.dylib`、**`/System/Library/Extensions/libOSMesa.8.dylib`**、`/usr/lib/libSystem.B.dylib` |
| `backboardd/backboardd`（1 182 960 B，ad-hoc 4 KiB，74 entitlements 内嵌） | `2e1a512cfb6bd1bcf3132f25821b1a37da66ec8c`（full `2e1a512cfb6bd1bcf3132f25821b1a37da66ec8c63f04d5be50a5efb0452695d`） | `f5436123ca366d54f274d5b8b1629fe3a8d4333c643eed9a1f70f3feb0f56340` | `otool -L` 最后一条：`/System/Library/Extensions/libhackios-gl.dylib (compatibility version 0.0.0, current version 0.0.0)`；`otool -hv`: `MH_MAGIC_64 ARM64 EXECUTE ncmds 64 sizeofcmds 7824` |

单独重跑 bbd 工作流也通过：run
[49366843703](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49366843703)
（`macos-15-intel`，31 s），artifact `NativeAdrenoMetal-bbd-ios16.5`（id `16797922938`，
1 822 486 B，tar 445 053 B，sha256 `aa5c6b00ad48351729a599dd19ccad72352816340fd385ae1a6bfe769ea1f65e`），
其中 backboardd 的 cdhash/sha256 与上表一致。

**其它记录**：`gpu-gles-ios16` 也从 `macos-15` 改到 `macos-15-intel`（arm64 池排队 15 分钟被
GitHub 取消两次）；在 Intel runner 上 Homebrew 在 `/usr/local`，`build-gles.sh` 改成
`brew --prefix` 取前缀，否则会用到 Xcode 自带的 bison 2.3 导致 Mesa 的 `glcpp-parse.y` 语法
错误（上一 run 已记录该失败，本 run 修复）。库放 addon 的 `addons/` 根即
`/System/Library/Extensions/<name>`，backboardd 需对应 owner trust/trust cache 并用 bindfs
覆盖 `/usr/libexec/backboardd`；实机 mmap 是否放行仍待上机验证。

## ufs276 inject：libhackios.dylib + 双 LC_LOAD_DYLIB backboardd

任务里提到的 `scripts/hackios-inject-gpu.c` / `scripts/build-hackios-inject-ci.sh`（commit
`1a0c32f`）在远端 `gpu-ios16-ci` 上不存在，于是按任务要求自己从 userland pin
`anarhiangoodman/hackios-xnu-userland @ d2b9ab37b490637f56324c19242b09f3fca2c081` 的
`userland/src/inject/inject.c`（git blob 内容 sha256
`5ea901f3bda7178368529c67ffce8c29b45d6f89fe30f8b4f44b1321cfd56c69`）抽出 GPU/显示部分：

- `scripts/hackios-inject-gpu.c`（785 行，sha256 `5b47137c12bd853a3b0db6edd27193af4ba926bbb93b47253ac67a9b9b17cc55`）：
  保留 `-[CAWindowServer _detectDisplays]` hook（`MTL_DEVICE_ARRAY 0x1e1efe9a0`，把 Metal device
  从数组移除；`camtl=1` 时保留）、`CA::WindowServer::AppleCLCDDisplay` / `EAGLServer` /
  `GLESContext` 虚表 hook（每个都先比对 20F66 期望地址 + slide，EAGLServer renderer vtable
  0x1882e2548 等）、`gl=0/1`（`AnnibaleGPU` 服务判定）、`ca_vbl=1`（`CA_FORCE_TIMER`）、
  `caenv=NAME=VALUE`、`glcompile`/`glsb3`/`glyes`；`ANNIBALE_GL` 指向
  `/System/Library/Extensions/libhackios-gl.dylib`，`ANNIBALE_CA_FUNCTIONS` 从
  `userland/src/gfx/annibale_gl.h` 内嵌。
  剔除了 HID/touch（`inject_touch.inc`、`input_start`、`watch_window_server_loop`）和
  CoreBrightness 环境光 hook，也不含 SpringBoard 注入；CI 的 `source_checks` 对 9 项 hook 存在性
  + `no_HID_or_input` + `no_SpringBoard_hooks` 全部为 true，并核对 upstream inject.c sha256。
- `scripts/build-hackios-inject-ci.sh`：`xcrun --sdk iphoneos clang -target arm64-apple-ios16.5`
  编出 `libhackios.dylib`，install_name `/System/Library/Extensions/libhackios.dylib`，
  `codesign --force --sign - --pagesize 4096 --identifier org.blu-sharky.hackios --timestamp=none`，
  `--verify --strict`，记录 cdhash/sha256/minos/sdk/otool -L/-hv。

**inject artifact**：run
[49453575231](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49453575231)
（commit `ae06f19`，`macos-15-intel`，job 35 s，**success**），artifact
**`NativeAdrenoMetal-inject-ios16.5`**（id `16839217287`，10 871 863 B，tar 4 902 829 B，
sha256 `3623c6134283b5875d6019ff1ec411baa341edf2cd337e1d7aa2954b827285b3`），`missing=[]`。
取回：`gh run download 49453575231 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-inject-ios16.5`。

| 产物 | 新 cdhash | sha256 | 路径 / otool -L |
| --- | --- | --- | --- |
| `addons/libhackios.dylib`（90 400 B，minos 16.5/sdk 18.5） | `b255df9cf89a2ea3ea9eefaf4f6a9e8616311979`（full `b255df9cf89a2ea3ea9eefaf4f6a9e86163119792ed7806c934ca70761e2641f`） | `343104ca252787dec67505eadcd276be8c981641e9792d51f38997073046e127` | install_name `/System/Library/Extensions/libhackios.dylib`；`otool -L`: 自身、CoreFoundation、IOKit、`/usr/lib/libobjc.A.dylib`、`/usr/lib/libSystem.B.dylib` |
| `backboardd/backboardd`（1 182 960 B，ad-hoc 4 KiB，74 entitlements 内嵌回读一致） | `e66afa3e9bcb6360426bb0bcfa5cc5257fdfeb4d`（full `e66afa3e9bcb6360426bb0bcfa5cc5257fdfeb4d8bb0e3512726f1bb514938fc`） | `529981866215d0a3963b88bf4e1331f3fbbd973ca4cfc56789ab4f56b7cb2e43` | 新注入两条 LC_LOAD_DYLIB：offset 7784 `/System/Library/Extensions/libhackios-gl.dylib`、offset 7856 `/System/Library/Extensions/libhackios.dylib`（各 72 B；`ncmds 63→65`、`sizeofcmds 7752→7896`、header padding 552→408，文件大小不变）；`otool -L` 末两条即这两条；`otool -hv` `MH_MAGIC_64 ARM64 EXECUTE ncmds 65 sizeofcmds 7896` |
| `addons/libOSMesa.8.dylib`（未变，来自 run 49369634839） | `4998da8e4689ff07e303232ccdcabe524c33cd70` | `726fc1b56e55f8cb6d85d14c63e5dcfdd76d1ab0d88aa6d19ce18ba45aea2181` | install_name `/System/Library/Extensions/libOSMesa.8.dylib`；sha256 与 cdhash 与上一 artifact 一致（`cdhash_matches_previous=true`） |
| `addons/libhackios-gl.dylib`（未变，来自 run 49369634839） | `64cf2b843026474f5322a7bc9b74394601adbcaf` | `b995229a3740f35235d3670aea15ab4e1aff32b0e843f20786a70b56f9bf790c` | install_name `/System/Library/Extensions/libhackios-gl.dylib`；`otool -L` 含 `/System/Library/Extensions/libOSMesa.8.dylib` |

artifact 里还有 `backboardd/{entitlements.xml,inject-report.json,sign.json,otool-hv.txt}`、
`otool-L-*.txt`、`cdhashes.txt`、`SHA256SUMS`、`manifest.json`（pins/source_checks/三者
cdhash 与 otool -L）、`logs/`、`README.md`。单独重跑 bbd 工作流 run
[49453353291](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49453353291)
（artifact id `16838169966`）也通过同一套双 dylib 注入/签名。

**为让 GPU 子集编过做的两处修正**：生成文件最初缺 `ANNIBALE_CA_FUNCTIONS`（在
`annibale_gl.h` 里，已内嵌）；upstream inject.c 的期望 sha 初版用了本地 CRLF 副本的
`00885cd6…`，真实 blob（LF）是 `5ea901f3…`，已改正并使 CI 校验 `upstream_inject_verified=true`。
`gpu-gles-ios16` 也已改成构建 libhackios + 双 dylib backboardd 并把 libhackios 打进
`addons/`，最新 commit 的 gles 重跑见本文件末尾/后续 run。

### ufs279：无条件 renderer/EAGLContext 选择日志（run 49491460284）

实机 ufs279 只有 `shader compiler watched` + `window server hooks installed`，于是把内核 worker 的
`hackios-inject-logs.patch`（71 行，sha256
`bd0a8937159eb92210a1c7a208354498a9c4d8f62fd02a91ee71525ea2ae8437`）等价应用到
`scripts/hackios-inject-gpu.c`：先对 pin d2b9ab37 的 upstream `inject.c` 应用该 patch（8 个 hunk），
再用按段落标记的生成器重新抽 GPU/显示子集（保留之前的全部适配），新源文件 797 行、sha256
`523118b0d664d7d41dd91015abc6cf5e02893a4cb290041daa4264623e3c1cf6`，patch 文件本身放在
`scripts/hackios-inject-logs.patch`。新增的 9 条无条件 `say()`：

- `EAGLServer::renderer CALLED failed=%d`（每次 `my_renderer` 调用）
- `_detectDisplays CALLED once=%d`
- `_detectDisplays hook probe cls=%p method=%p impl=%#lx expected=%#lx`
- `_detectDisplays hook INSTALLED`
- `opengl_es: path=%s access=%d`、`opengl_es: wanted=%d gl_loaded=%d`、`opengl_es: dlopen %s OK`
- `init pid=%d name=%s`、`shared-cache base=%p slide=%#lx`

`build-hackios-inject-ci.sh` 额外校验 patch sha256 与 9 条日志字符串存在（`has_ufs279_logs=true`、
`logs_patch_verified=true`），`package-inject.py` 把 `logs_patch` 写进 manifest pins；构建出的
`libhackios.dylib` 二进制里 9 条字符串逐个确认存在。

run [49491460284](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49491460284)
（commit `c90b0c5`，`macos-15-intel`，job 37 s，**success**），artifact
**`NativeAdrenoMetal-inject-ios16.5`**（id `16854884066`，10 873 004 B，tar 4 903 424 B，
sha256 `25fe444b73fe5d737f5e440b9411fc37f4432f3948c6e129de08d11c2fc21904`），`missing=[]`。
取回：`gh run download 49491460284 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-inject-ios16.5`。

| 产物 | cdhash | sha256 |
| --- | --- | --- |
| `addons/libhackios.dylib`（90 512 B，minos 16.5/sdk 18.5，含 9 条 ufs279 日志；install_name `/System/Library/Extensions/libhackios.dylib`） | **`fb627f5f52cf5ccf39b48cfc5da668a5f5a860e0`**（full `fb627f5f52cf5ccf39b48cfc5da668a5f5a860e0d458ca80777472288f534e80`） | `65422b7bf24a449ec44b61de565c2c5a88bb3821a29d2ad000b551f868886808` |
| `backboardd/backboardd`（1 182 960 B；重新注入+重签，因输入与路径未变，cdhash 与上一 run 相同） | `e66afa3e9bcb6360426bb0bcfa5cc5257fdfeb4d` | `529981866215d0a3963b88bf4e1331f3fbbd973ca4cfc56789ab4f56b7cb2e43` |
| `addons/libOSMesa.8.dylib`（未变） | `4998da8e4689ff07e303232ccdcabe524c33cd70` | `726fc1b56e55f8cb6d85d14c63e5dcfdd76d1ab0d88aa6d19ce18ba45aea2181` |
| `addons/libhackios-gl.dylib`（未变） | `64cf2b843026474f5322a7bc9b74394601adbcaf` | `b995229a3740f35235d3670aea15ab4e1aff32b0e843f20786a70b56f9bf790c` |

`otool -L addons/libhackios.dylib`：自身 `/System/Library/Extensions/libhackios.dylib`、CoreFoundation、
IOKit、`/usr/lib/libobjc.A.dylib`、`/usr/lib/libSystem.B.dylib`；`otool -L backboardd/backboardd`
末两条仍为 `/System/Library/Extensions/libhackios-gl.dylib` 与
`/System/Library/Extensions/libhackios.dylib`，`otool -hv` `ncmds 65 sizeofcmds 7896`，74 entitlements
内嵌回读一致。另外 `gpu-gles-ios16` 的最新重跑
[49453743292](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49453743292)
（commit `ae06f19`）也成功，artifact id `16840546970`（16 230 683 B），确认 gles workflow 构建
libhackios + 双 dylib backboardd 的改动可用。

## ufs289 sb-inject：最小 SpringBoard 显示/activation 注入库

内核 worker 提供了最小源码 `hackios-inject-sb-min.c`（5213 B，sha256
`67c53c5515b0325a8084e79e71f77ad117fceb0586b59b028ada3812c9372603`，从 hackios userland
inject_sb.c 的 iOS 16.5 历史 pin 提取，只保留显示/activation：`SBLockdownManager
-_setupActivationState`（unslid `0x1c4bc8dfc`）置 activation state=2、`SBSetupManager
-_setSetupRequiredReason:`（`0x1c4cdd3a4`）强制 0、10 s 后 `SBLockScreenManager
unlockUIFromSource:withOptions:`（source 24），boot-arg `autounlock=0` 可关；不含
HID/touch、media、蜂窝/状态栏、tweaks、电池、snapshot、vibrancy、poster switcher、layer
dump、long-press hook）。源码原样进仓库 `scripts/hackios-inject-sb-min.c`（**未改一行代码**），
只新增 CI 包装 `scripts/build-hackios-inject-sb-ci.sh`：

- 编译参数与提供的脚本一致：`xcrun -sdk iphoneos clang -arch arm64 -miphoneos-version-min=16.5
  -O2 -fblocks -dynamiclib -install_name /System/Library/Extensions/libhackios-sb.dylib
  -framework Foundation -framework CoreFoundation -lobjc`（CI 额外显式 `-isysroot
  $(xcrun --sdk iphoneos --show-sdk-path)`）；
- `codesign --force --sign - --pagesize 4096 --identifier com.apple.SpringBoard --timestamp=none`，
  `--verify --strict`；
- CI 侧 source_checks：SBLockdownManager/_setupActivationState/0x1c4bc8dfc、SBSetupManager/
  _setSetupRequiredReason:/0x1c4cdd3a4、autounlock=0、SBLockScreenManager/unlockUIFromSource:
  withOptions:/source 24 全部存在，且代码部分不含 IOHID/BackBoardHID/inject_touch/
  SBSLockScreenService/SpringBoardServices、CoreTelephony/AVCapture/AVFoundation/inject_media/
  telephony/battery/tweaks（manifest `source_checks` 全 true；二进制里也确认没有这些字符串）。

工作流 `gpu-sb-inject-ios16.yml`（`macos-15-intel`）+ `.github/sb-inject/package-sb-inject.py`：
run [49507086530](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49507086530)
（commit `4f885ea`，job 30 s，**success**），artifact
**`NativeAdrenoMetal-sb-inject-ios16.5`**（id `16861924038`，32 265 B），payload 目录
`sb-payload/NativeAdrenoMetal-sb-inject-ios16.5/`（tar 8 264 B，sha256
`381e9ee39b6fc7b303648d63859d997b98ebb92026ad4ed8f3a2f19fa8fbb7ea`），`missing=[]`。
取回：`gh run download 49507086530 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-sb-inject-ios16.5`，
解压出 `sb-payload/NativeAdrenoMetal-sb-inject-ios16.5/` 放
`/opt/in2020/gles-ci5/sb-inject/`。

| 项 | 值 |
| --- | --- |
| `addons/libhackios-sb.dylib` | 70 480 B，arm64 iOS 16.5，minos 16.5 / sdk 18.5，install_name `/System/Library/Extensions/libhackios-sb.dylib`，ad-hoc（`flags=0x2(adhoc)`，`Page size=4096`），identifier `com.apple.SpringBoard` |
| cdhash | `282003b0930a0cd9a94e3af551ef4bab8446e3f0`（full `282003b0930a0cd9a94e3af551ef4bab8446e3f016c707f0919865ddfb2072ee`） |
| sha256 | `d31c05ef28823c42d5d46beb3ae6b70b4c6c2885575625000dc596cb94f4ddcc` |
| `otool -L` | 自身 `/System/Library/Extensions/libhackios-sb.dylib`、`/System/Library/Frameworks/Foundation.framework/Foundation`、`/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation`、`/usr/lib/libobjc.A.dylib`、`/usr/lib/libSystem.B.dylib` |
| `otool -hv` | `MH_MAGIC_64 ARM64 DYLIB ncmds 21 sizeofcmds 1592 NOUNDEFS DYLDLINK TWOLEVEL NO_REEXPORTED_DYLIBS` |
| artifact 内容 | `addons/libhackios-sb.dylib`、`manifest.json`（cdhash/sha256/size/otool/pins/source_checks）、`cdhashes.txt`、`SHA256SUMS`、`otool-L.txt`、`otool-hv.txt`、`codesign-dvvv.txt`、`README.md`、`logs/{inject.log,libhackios-sb.json}` |

上机：`addons/libhackios-sb.dylib` 放到 `/System/Library/Extensions/`（addon addons/ 根），
SpringBoard 通过其 launchd plist 的 `DYLD_INSERT_LIBRARIES`（或 LC_LOAD_DYLIB 重签）加载，
cdhash 追加 owner trust，并在 `hackios-gles=1` 下按精确 launch-constraint 放行 SpringBoard。

### ufs291：libhackios-sb v2（UIScreen 日志 / snapshot 格式 / vibrancy / 解锁重试，run 49513336013）

内核 worker 的 v2 源码原样提交为 `scripts/hackios-inject-sb-v2.c`（8350 B，sha256
`b635a99bad61c802c10fb8909c40a288cd7bd55971ce903d7fcde17c028682c2`，**未改源码**）并在
`gpu-sb-inject-ios16.yml` 里改用 `scripts/build-hackios-inject-sb-v2-ci.sh` 构建（新增
`-framework UIKit -framework CoreGraphics`）：

- 唯一 CI 适配：**编译时加 `-x objective-c`**。v2 源文件仍是 `.c`，但 `#include
  <UIKit/UIKit.h>` 的头文件里有 `@class` 等 Objective-C 语法，按 C 编译会报
  `expected identifier or (`. 源码保持不变；该适配记录在 `manifest.pins.ci_adaptations`
  与 `build/.../libhackios-sb.json.ci_adaptations`。
- v2 新增内容（manifest `pins.hooks` 与 `source_checks` 全 true，二进制里逐条确认字符串存在）：
  `SBLockdownManager -_setupActivationState CALLED prev=&` 日志、`SBSetupManager
  -_setSetupRequiredReason CALLED reason=`、`XBApplicationSnapshotManifestImpl
  +_outputFormatForSnapshot:`（`0x1f1c91480UL`，opaque snapshot 返回 3 JPEG，否则 0 PNG）、
  `BSUIVibrancyEffectViewDisabled=YES`（CFPreferences，plain vibrancy fallback）、
  `UIScreen` `mainScreen` 的 bounds/nativeBounds/scale 日志（init/activation/t+5s）、
  2 s 后开始每 1 s 重试最多 120 次的 `SBLockScreenManager
  unlockUIFromSource:withOptions:`（source 24，`autounlock=0` 可关）；仍然不含
  HID/touch、media、蜂窝/状态栏、tweaks、battery 钩子（代码与二进制均无对应字符串）。

run [49513336013](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49513336013)
（commit `de38f9f`，`macos-15-intel`，job 27 s，**success**），artifact
**`NativeAdrenoMetal-sb-inject-ios16.5`**（id `16864584888`，42 255 B），解压目录
`sb-payload/NativeAdrenoMetal-sb-inject-ios16.5/`（tar 10 849 B，sha256
`75deccc570425eef4dceb3ea14aa1fd311de48dceed486e0e07d8e2497de33ed`），`missing=[]`。
取回：`gh run download 49513336013 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-sb-inject-ios16.5`，
放 `/opt/in2020/gles-ci7/sb-inject-v2/`。

| 项 | 值 |
| --- | --- |
| `addons/libhackios-sb.dylib`（v2） | 71 744 B，arm64 iOS 16.5，minos 16.5 / sdk 18.5，install_name `/System/Library/Extensions/libhackios-sb.dylib`，ad-hoc 4 KiB（`flags=0x2(adhoc)`），identifier `com.apple.SpringBoard` |
| cdhash | `53c1d7dbd47868b99bcbab11bc00d25a7eee5b07`（full `53c1d7dbd47868b99bcbab11bc00d25a7eee5b07690c43a9bb48815d1213764c`） |
| sha256 | `4ee41d21b4e0b22c5cfe5469f238dd80daf0299b2cbc1e773745f47d83e5f544` |
| `otool -L` | 自身 `/System/Library/Extensions/libhackios-sb.dylib`、Foundation、CoreFoundation、UIKit、CoreGraphics、`/usr/lib/libobjc.A.dylib`、`/usr/lib/libSystem.B.dylib` |
| `otool -hv` | `MH_MAGIC_64 ARM64 DYLIB ncmds 23 sizeofcmds 2080 NOUNDEFS DYLDLINK TWOLEVEL NO_REEXPORTED_DYLIBS` |
| artifact 内容 | `addons/libhackios-sb.dylib`、`manifest.json`（cdhash/sha256/size/otool/source_checks/hooks/ci_adaptations）、`cdhashes.txt`、`SHA256SUMS`、`otool-L.txt`、`otool-hv.txt`、`codesign-dvvv.txt`、`README.md`、`logs/` |

上机：用 v2 的 `addons/libhackios-sb.dylib`（trust 追加新 cdhash `53c1d7db…`，取代 v1
`282003b0…`）更新 addon；`SpringBoard` 副本（`7872045a…`）的 `LC_LOAD_DYLIB` 路径不变，
overlay/launch allow 保持。

### ufs292：libhackios-sb v3（构造器崩溃修复，run 49516935339）

v2 在构造函数里直接调用 `UIScreen mainScreen` 过早抛 `NSInternalInconsistencyException`，v3
内核 worker 源码原样提交为 `scripts/hackios-inject-sb-v3.c`（9466 B，sha256
`dc2e36c6831a83d8aa5e6e9e0702d1127b662792d8a06cb33f4632c4eefeaad6`，**未改源码**），
由 `scripts/build-hackios-inject-sb-v3-ci.sh` 在 `gpu-sb-inject-ios16.yml` 里构建：

- 构建参数沿用提供的配方：`-fblocks -fobjc-exceptions -dynamiclib -framework Foundation
  -framework CoreFoundation -framework UIKit -framework CoreGraphics -lobjc`，install_name
  `/System/Library/Extensions/libhackios-sb.dylib`，ad-hoc 4 KiB `--identifier
  com.apple.SpringBoard --timestamp=none`，`--verify --strict`。
- 唯一 CI 适配：**再加 `-x objective-c`**（v3 仍是 `.c` 但 `#include <UIKit/UIKit.h>` 且用
  `@try/@catch`，C 模式报 `expected identifier or (`）；源码未改，记在
  `manifest.pins.ci_adaptations`。
- 构造器静态检查（`manifest.pins.constructor_check`）：`hackios_sb_init` 里没有
  `UIScreen`/`mainScreen`（`ctor_has_uikit=false`），所有 `log_screen`/`unlock_state_log`/
  `unlock_attempt` 调用都在 `dispatch_after` 块里（`log_screen`×2、`unlock_state_log`×2、
  `unlock_attempt`×1），构造器只做 runtime hook（SBLockdownManager/SBSetupManager/
  XBApplicationSnapshotManifestImpl）、`CFPreferencesSetAppValue(BSUIVibrancyEffectViewDisabled,
  YES)`、读 bootarg `autounlock=0`、2 s 后解锁重试与 t+5s/t+10s 主队列日志。
- `source_checks` 24 项全 true：`_setupActivationState CALLED` / `_setSetupRequiredReason
  CALLED` 日志、`_outputFormatForSnapshot:`（`0x1f1c91480`，JPEG 3/PNG 0）、
  `BSUIVibrancyEffectViewDisabled`、`t+5s`/`t+10s` 延迟日志、`mainScreen nil` 防御与
  `@try/@catch`、1 s×120 次解锁重试、`autounlock=0`，且无 HID/媒体/蜂窝/tweaks/电池钩子；
  构建出的 dylib 里逐条确认了这些字符串（`t+5s`、`t+10s`、`mainScreen nil`、
  `exception while reading UIScreen`、`unlock attempt=%u exception; retry` 等）。

run [49516935339](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49516935339)
（commit `c35c069`，`macos-15-intel`，job 17 s，**success**），artifact
**`NativeAdrenoMetal-sb-inject-ios16.5`**（id `16865169866`，47 442 B），解压目录
`sb-payload/NativeAdrenoMetal-sb-inject-ios16.5/`（tar 12 154 B，sha256
`5d0bf60e9e440d84674672363bd0e5a30c8b01454e96af2d158e3b83afdfb4ee`），`missing=[]`。
取回：`gh run download 49516935339 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-sb-inject-ios16.5`，
放 `/opt/in2020/gles-ci8/sb-inject-v3/`。

| 项 | 值 |
| --- | --- |
| `addons/libhackios-sb.dylib`（v3） | 72 464 B，arm64 iOS 16.5，minos 16.5 / sdk 18.5，install_name `/System/Library/Extensions/libhackios-sb.dylib`，ad-hoc 4 KiB（`flags=0x2(adhoc)`），identifier `com.apple.SpringBoard` |
| cdhash | `f2398b6738432d47f54f8ea4f70c755ac00ec086`（full `f2398b6738432d47f54f8ea4f70c755ac00ec086cc35895a00e9f511a73857a0`） |
| sha256 | `7fced8ac3199409a3e9af882d50ccfeac0f03e195322ad42224d8e9af24deaa0` |
| `otool -L` | 自身 `/System/Library/Extensions/libhackios-sb.dylib`、Foundation、CoreFoundation、UIKit、CoreGraphics、`/usr/lib/libobjc.A.dylib`、`/usr/lib/libSystem.B.dylib` |
| `otool -hv` | `MH_MAGIC_64 ARM64 DYLIB ncmds 23 sizeofcmds 2160 NOUNDEFS DYLDLINK TWOLEVEL NO_REEXPORTED_DYLIBS` |
| artifact 内容 | `addons/libhackios-sb.dylib`、`manifest.json`（cdhash/sha256/size/otool/source_checks/ci_adaptations/constructor_check）、`cdhashes.txt`、`SHA256SUMS`、`otool-L.txt`、`otool-hv.txt`、`codesign-dvvv.txt`、`README.md`、`logs/` |

上机：addon 换 v3 的 `libhackios-sb.dylib`，trust 追加 `f2398b67…`（取代 v2 `53c1d7db…`）；
`SpringBoard` 副本（`7872045a…`）与 launch allow 不变。

## ufs290 springboard-inject：重签已注入的 SpringBoard 副本

内核 worker 提供的输入原样提交到仓库：

- `.github/assets/springboard/SpringBoard.bin`（原版 stub，112 048 B，sha256
  `7926a1ba0b115cf45102b2c3d8e4eb7bc9c84bcf70b573d2a798690d9148059c`，`ncmds 21`、
  `sizeofcmds 1336`、header_end 1368、first section `0x3fa8`）；
- `.github/assets/springboard/SpringBoard.injected`（112 048 B，sha256
  `2ed047e238141cc39387063604e5e32dc50157b60d55a9a4bb958199af92a26b`，在 header padding
  里插了 72 字节 `LC_LOAD_DYLIB /System/Library/Extensions/libhackios-sb.dylib`，
  `ncmds 22`、`sizeofcmds 1408`、header_end 1440，section 未移动）；
- `.github/springboard-inject/inspect_springboard.py` 校验两者 sha256/header/依赖表，并确认
  从 first section（16296）到文件尾逐字节相同（`sections_identical_from_first_section=true`、
  `header_padding_used_bytes=72`、`file_size_unchanged=true`）。

`scripts/build-springboard-inject-ci.sh`（CI 化的内核 worker 配方）：`codesign -d
--entitlements :-` 从原版导出 **388 个 entitlements**（plist 35 393 B，sha256
`f6a7626a76e80015b5e9bfdb13a70042165ec7389c69ffbb5efeda9f505041d6`）→ 复制 injected →
`codesign --remove-signature` → `codesign --force --sign - --pagesize 4096 --identifier
com.apple.SpringBoard --timestamp=none --entitlements <orig>`（被拒时记录错误并降级为无
entitlements 重签，本 run 未触发）→ `codesign --verify --strict` → 检查 `otool -L` 含
`libhackios-sb.dylib`、`otool -hv` 为 ncmds 22 / sizeofcmds 1408 → 回读内嵌 entitlements
与导出结果逐项比较（`entitlements_roundtrip_equal=true`）。

工作流 `gpu-springboard-inject-ios16.yml`（`macos-15-intel`）+ `.github/springboard-inject/
package-springboard.py`：run
[49509664577](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49509664577)
（commit `6fea532`，job 13 s，**success**），artifact
**`NativeAdrenoMetal-springboard-inject-ios16.5`**（id `16864635606`，108 871 B），解压后
`springboard-payload/NativeAdrenoMetal-springboard-inject-ios16.5/`（tar 27 546 B，sha256
`76402a2e061c97b069ed607692862f2e9a656fd602d163b7c933b2af0673d68f`），`missing=[]`。
取回：`gh run download 49509664577 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-springboard-inject-ios16.5`，
放 `/opt/in2020/gles-ci6/springboard-inject/`。

| 项 | 值 |
| --- | --- |
| `springboard/SpringBoard` | 112 048 B（`--remove-signature` 后重签仍保持原大小），minos 16.5 / sdk 16.5，identifier `com.apple.SpringBoard`，ad-hoc（`Signature=adhoc`，`pagesize 4096`），388 entitlements 内嵌 |
| cdhash | `7872045a6d0b21ea8155f0b7945e988439295cbe`（full `7872045a6d0b21ea8155f0b7945e988439295cbe2987f97f707ae0190c964f20`） |
| sha256 | `82a7d133f2b53857077bda4576590a2afc330368718b28906698529a41ffdc88` |
| `otool -L` | `SpringBoard.framework/SpringBoard`、`Foundation`、`/usr/lib/libobjc.A.dylib`、`/usr/lib/libSystem.B.dylib`、**`/System/Library/Extensions/libhackios-sb.dylib`** |
| `otool -hv` | `MH_MAGIC_64 ARM64 EXECUTE ncmds 22 sizeofcmds 1408 NOUNDEFS DYLDLINK TWOLEVEL PIE` |
| artifact 内容 | `springboard/SpringBoard`、`springboard/SpringBoard.entitlements.plist`、`manifest.json`（cdhash/sha256/size/otool -L/-hv/entitlements 摘要/SpringBoard.injected 校验）、`cdhashes.txt`（含 full cdhash）、`SHA256SUMS`、`otool-L.txt`、`otool-hv.txt`、`codesign-dvvv.txt`、`README.md`、`logs/{inject.log,sign.json,inputs.json}` |

上机：`springboard/SpringBoard` 用 union overlay 放 `/System/Library/CoreServices/SpringBoard.app/SpringBoard`，
新 cdhash 追加 owner trust，保留 SpringBoard launch allow，`libhackios-sb.dylib` 在
`/System/Library/Extensions/`。

## GLES / Mesa 26.2.5 OSMesa + libhackios-gl（gpu-gles-ios16，已构建）

按 dekefake/hackios-op8pro 的提示（`docker/build-mesa.sh`、`docker/build-userland-gl.sh`、
`tools/macdev/glbuild`、`tools/macdev/ubuild`），源码与配方在 userland 仓库里（kernel 仓库
`common/setup.sh` 把 `oosexgang/hackios-xnu-userland` 检出到同一棵树；上游仓库现在只有
README，内容在 fork `anarhiangoodman/hackios-xnu-userland` 分支 `songyuan`，本次 pin 在
commit `d2b9ab37b490637f56324c19242b09f3fca2c081`）：`tools/mk-mesa.sh` 的 **REBASE=26**
基线（Mesa 26.2.5 tarball sha256 `794b3d1729075dae7ebd47c7283b7ca0cdb5dec668f7f11cc0a5d82f6138a0a5`，
应用 `tools/mesa/*.patch` + `tools/mesa/rebase-26/*.patch`，`src/annibale-drm` 代替 libdrm，
`tools/mesa/air` 作为 `src/compiler/air`）、`userland/src/gfx/{eagl.c,gl_osmesa.c}`、
`mkeagl.py`、`eagl_slots.txt`。

`.github/workflows/gpu-gles-ios16.yml` + `.github/gles/{build-gles.sh,package-gles.py}` 在
macos-15 上完成：

1. clone userland（pin `d2b9ab37…`）、下载 mesa-26.2.5（校验 sha256）、按顺序应用 54 个补丁
   （**54/54 全部 `--fuzz=0` 通过，0 跳过**）、复制 annibale-drm / air；
2. meson（`osmesa=true`、`gallium-drivers=softpipe,freedreno`、`freedreno-kmds=msm`、
   `gles2=true`、`opengl=true`、llvm disabled、tests off）用 Xcode 16.4 clang 17 +
   iPhoneOS 18.5 SDK 交叉编译到 `arm64-apple-ios16.5`（替代 theos/cctools；brew gpatch
   2.8.1、bison 3.8.2、flex 2.7.17，venv meson 1.12.1 + ninja）；
3. 只构建 `src/gallium/targets/osmesa/libOSMesa.8.dylib`（默认 all 还会编 `ir3_delay_test`，
   那个测试不在交付里）；strip `-x`，install_name 改为
   `/private/var/ngpu/lib/libOSMesa.8.dylib`（原配方 `/annibale/lib/`，按任务改到 ngpu 并记录）；
4. `mkeagl.py` 用 Mesa 的 `gl.xml` 与 OSMesa 导出的 gl* 生成 `eagl_gen.h`（409 条：356 透传、
   30 手工、23 无对应函数），编译 `eagl.c + gl_osmesa.c` 成
   `libhackios-gl.dylib`（install_name `/private/var/ngpu/lib/libhackios-gl.dylib`，链接
   libOSMesa.8.dylib + CoreFoundation/IOKit/IOSurface/libobjc）；
5. 两个库都用 4 KiB 页 ad-hoc 签名，manifest 记录 cdhash/sha256/minos/sdk/install_name/
   依赖列表/pins；`missing=[]`。

| 项 | 值 |
| --- | --- |
| run | [49284510498](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49284510498)（commit `e038b26`，job 3 min 36 s，**success**） |
| artifact | **`NativeAdrenoMetal-gles-ios16.5`**（id `16750382727`，14 329 745 B） |
| payload tar.gz | 4 707 417 B，sha256 `88ae84d13ddc63f550b5749e18ce6ffd257495e342c4d7348c6a4805011f019e` |
| `lib/libOSMesa.8.dylib` | 19 061 344 B，minos 16.5 / sdk 18.5，cdhash `3fac43ed0eb7450c4216d59a045eac901b7540f5`，sha256 `6c1e19d92125f31a54c41d23a7ca882d0342c8c5af3994733c29a7847de9a1d1`，install_name `/private/var/ngpu/lib/libOSMesa.8.dylib` |
| `lib/libhackios-gl.dylib` | 546 464 B，minos 16.5 / sdk 18.5，cdhash `bc4af482cc26e1a282f379e165393b518c8e7f59`，sha256 `dc828fc811cb126247deb0adc55f7b5099f6227789bcc7d03a68ba301c593e38`，install_name `/private/var/ngpu/lib/libhackios-gl.dylib` |
| Mesa pin | 26.2.5，tarball sha256 `794b3d1729075dae7ebd47c7283b7ca0cdb5dec668f7f11cc0a5d82f6138a0a5`，54/54 补丁 |
| userland pin | `anarhiangoodman/hackios-xnu-userland` @ `d2b9ab37b490637f56324c19242b09f3fca2c081`（branch `songyuan`） |
| 取回 | `gh run download 49284510498 -R github.com/zhangp996/UniXNU-instantnoodlep -n NativeAdrenoMetal-gles-ios16.5` |

**一套同库、两种运行时后端**：按任务允许只构建一套 `softpipe,freedreno` 合并库——按
mk-mesa 的约定，运行环境设 `OSMESA_SOFTWARE=1` 时走 softpipe（不依赖 HKGPU，可先验证
eagl/gl_osmesa 注入链路），未设置且内核提供 AnnibaleGPU 时走 freedreno FD650。

**为让该分支能编译做的两处 CI 适配**（都在 `status.json`/`manifest.mesa` 里记录）：

- `rebase-26/0012-fd-shadow-guard-probes.patch` 声明并调用 11 个 `void rwa_*` 探针守卫，但这个
  分支没有提供它们的定义，link 时 undefined；CI 生成 no-op 定义对象
  （`rwa_copy_box_guard/rwa_copy_record/rwa_copy_rect_guard/rwa_dst_parts/rwa_map_anomaly/`
  `rwa_map_guard/rwa_map_parts/rwa_map_unsync_guard/rwa_staging_guard/rwa_subdata_caller/`
  `rwa_subdata_guard`）经 meson `c_link_args`/`cpp_link_args` 链入，`mesa_shims=rwa_probes_noop`；
  只关掉这 11 个 shadow/copy 探针打印，不影响 GL 路径。
- 默认 all 目标里的 `ir3_delay_test` 因同一原因缺 Darwin 测试链接符号，改为只构建
  `libOSMesa.8.dylib` 目标（`-Dbuild-tests=false` 仍在），交付物就是 OSMesa 与 eagl 库。

**注意**：ld64 对同源重建不保证逐字节一致，`libOSMesa.8.dylib` 的 cdhash 在不同 run 会变
（前一次 run `49283606696` 是 `0e17052e…`，本次是 `3fac43ed…`），`libhackios-gl.dylib` 两次
一致；trust cache 以最终 artifact 的 `manifest.json` 为准。CI 只做构建/签名/打包，GLES 渲染
与 freedreno FD650 路径仍需上机配合 HKGPU 验证。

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
- Turnip 的 arm64/arm64e 切片都已构建并随各自 bundle 交付；metal2vulkan 桥只构建了
  arm64（官方 arm64e 变体需要 nightly + build-std），arm64e 插件不带桥。桥/ Turnip 的
  运行结果要上机验证（CI 只做构建、链接与签名）。
- backboardd 注入 + GLES 两库已改到 `/System/Library/Extensions/`（见“路径迁移到
  /System/Library/Extensions”一节，新 cdhash `2e1a512c…` / `64cf2b84…` / `4998da8e…`），
  以绕开 backboardd 沙盒对 `/private/var/ngpu/lib` 的 mmap 拒绝；仍待上机确认。
- ufs290 的重签 SpringBoard（cdhash `7872045a…`，388 entitlements 内嵌）已在 run
  49509664577 产出；仍待上机（ufs290）。
- ufs292 的 libhackios-sb v3（cdhash `f2398b67…`，构造器不再直接调 UIScreen，t+5s/t+10s
  延迟日志 + @try/@catch）已在 run 49516935339 产出；仍待上机（ufs292）。
- ufs291 的 libhackios-sb v2（cdhash `53c1d7db…`，UIScreen/snapshot/vibrancy/unlock retry）
  已在 run 49513336013 产出；仍待上机（ufs291）。
- ufs289 的 libhackios-sb.dylib（cdhash `282003b0…`，SpringBoard 最小显示/activation）已在
  run 49507086530 产出；仍待上机（ufs289）。
- ufs279 的日志版 libhackios.dylib（cdhash `fb627f5f…`，含 9 条无条件日志）与双 dylib
  backboardd（cdhash `e66afa3e…`）已在 run 49491460284 产出；仍待上机（ufs279）。
- ufs276 的 libhackios.dylib（cdhash `b255df9c…`）与双 dylib backboardd（cdhash `e66afa3e…`）
  已在 run 49453575231 产出（见“ufs276 inject”一节）；仍待上机（ufs276）。
- backboardd 注入在 CI 里完成（ad-hoc + 原 74 项 entitlements，cdhash `3bcea617…`），
  上机需要对应 owner trust/trust cache 与 bindfs 覆盖；gpu-bbd-ios16 因 arm64 runner 排队
  超时改跑 macos-15-intel。
- GLES 渲染器（Mesa 26.2.5 OSMesa + libhackios-gl）已能在 CI 构建出两个 dylib（见
  “GLES / Mesa 26.2.5”一节）；`libOSMesa.8.dylib` 里 11 个 `rwa_*` 探针守卫用 no-op 适配，
  softpipe 路径与 freedreno FD650 路径都还没上机验证。
- `in2020-unlock` 依赖私有 SpringBoardServices 与 SBSLockScreenService 的授权；plist 以
  root 运行，但镜像 sandbox/trust 是否放行要实机确认，success 回调不等于解锁桌面。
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
