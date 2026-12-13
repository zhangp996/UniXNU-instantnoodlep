# iOS 16.5（xnu-8796）GPU 用户态 addon：CI 与插件 ABI

- **状态**：CI 全绿，一次运行产出 arm64 与 arm64e 两个可下载的
  `NativeAdrenoMetal.bundle`（均为 iOS 16.5 deployment target、4 KiB 页 ad-hoc 签名）。
  插件不再是空壳：它会打开自建内核 `IOAcceleratorES` 服务、用 selector 0 读 ABI 版本、
  selector 1 读能力位，然后交出一个 `MTLDevice` 骨架；**没有内核服务时打印原因并返回
  nil，不会崩**。本轮不改内核代码、不刷机。
- **分支**：`gpu-ios16-ci`（基于 `ufs52b-dev`，主分支未动）。
- **文件**：
  - `.github/workflows/gpu-addon-ios16.yml`（矩阵：arm64 / arm64e，两个 artifact）
  - `.github/addon/NativeAdrenoMetalABI.h`（**插件↔内核共享 ABI，ufs186 直接取用**）
  - `.github/addon/NativeAdrenoMetal.mm`（插件入口、IOKit 探测、MTLDevice 骨架）
  - `.github/addon/Info.plist`（`MetalPluginClassName=NativeAdrenoMetalDevice`）
  - `.github/addon/build.sh`（编译 + 签名 + 打包，输出 `build/<arch>/…`）
  - `.github/addon/test-nil.sh` + `.github/addon/tests/nil_test.mm`（宿主侧 nil 路径自检）

## Run 与 artifact

| 项 | 值 |
| --- | --- |
| run | [49152015773](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49152015773)（`push`，commit `dc35d2b`，**success**） |
| job | [build (arm64) · 17 s](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49152015773/job/151200825934) / [build (arm64e) · 25 s](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49152015773/job/151200825654) |
| artifact | `NativeAdrenoMetal.bundle-ios16.5-arm64`（id `16691788062`，72 935 B）<br>`NativeAdrenoMetal.bundle-ios16.5-arm64e`（id `16692340945`，73 282 B） |
| 取回 | `gh run download 49152015773 -R github.com/zhangp996/UniXNU-instantnoodlep` |

两个 artifact 都带 `build/<arch>/NativeAdrenoMetal.bundle`、tar.gz、`build-<arch>.log`、
`host-test.log`、`addon-manifest.json`、`sha256.txt`、`bundle-tree.txt`、`codesign.txt`、
`nm.txt`、`otool-l.txt`，以及一份 `NativeAdrenoMetalABI.h`（给内核 worker 的同一份头）。

> 之前的 run `49150362184`（264ff7d）也显示成功，但它的宿主自检实际上没执行：步骤少了
> `pipefail`，链接错误被 `tee` 吃掉了。修好 target 与 `pipefail` 后，`49150555840` 暴露了
> 探测路径的 double free（`IOServiceGetMatchingServices` 会消费 matching 字典，插件又
> `CFRelease` 了一次），`5d2f225` 修掉。上表的 run 是最终版本。

## Runner 与工具链

macos-13/14 已从 GitHub hosted runner 退役，按"有 iPhoneOS SDK"选定 `macos-15`
（arm64），job 里打印真实版本：

```
xcode:        Xcode 16.4 Build version 16F6
iphoneos sdk: 18.5
compile:      arm64-apple-ios16.5 / arm64e-apple-ios16.5
```

`-target *-apple-ios16.5` 把 `LC_BUILD_VERSION` 的 `minos` 钉在 16.5，`sdk` 记 runner 的
18.5；manifest 里 `iphoneos_sdk` 如实写 18.5。

## 产物与证据

两个 bundle 结构相同，都只有三项（`build.sh` 用 `ls -A` 断言）：

```
NativeAdrenoMetal.bundle/
├── NativeAdrenoMetal                110 016 B  Mach-O 64-bit bundle <arch>
├── Info.plist                         1 033 B
└── _CodeSignature/CodeResources       1 798 B
```

| 项 | arm64 | arm64e |
| --- | --- | --- |
| `file` | `Mach-O 64-bit bundle arm64` | `Mach-O 64-bit bundle arm64e` |
| Mach-O 头（本地复读） | magic `feedfacf`，cputype `0x0100000c`，cpusubtype `0`，filetype `8`（MH_BUNDLE） | 同左，cpusubtype `0x80000002`（arm64e） |
| `LC_BUILD_VERSION` | platform 2（iOS）、minos 16.5、sdk 18.5 | 同左 |
| `codesign` | `Format=bundle with Mach-O thin (arm64)`，`Page size=4096`，`Signature=adhoc`，`TeamIdentifier=not set` | 同左，thin (arm64e) |
| CDHash | `90da8a0365e9ba83fdbf7bfa7a4b84b72df60d8b` | `2a94640b11de7666a88a4d05801794dc84d70458` |
| 二进制 sha256 | `f69b2810fd1798a8504bc0ea4e7eea08542337c31aac8f2730623594ca80a1b8` | `757ebbc49666b754daa7cf31f16f02e34bf908ee556b9d949504b661b7916945` |
| tar.gz sha256 | `e59aca8459cecf6d3387a33798b1a4269a8037353ea910b7e23bda831bd66fc0` | `954d0545d6f4a98bf62d161cde659ca5014ad4388569001b3584074554699efd` |

`Info.plist`（13 项，`plutil -lint` 通过）：`MetalPluginName=NativeAdrenoMetal`、
`MetalPluginClassName=NSPrincipalClass=NativeAdrenoMetalDevice`、
`CFBundleExecutable=NativeAdrenoMetal`、`CFBundlePackageType=BNDL`、
`MinimumOSVersion=16.5`、`CFBundleSupportedPlatforms=[iPhoneOS]`。
`nm -gU` 可见 `T _NativeAdrenoMetalPluginKind`、`_OBJC_CLASS_$_NativeAdrenoMetalDevice`、
`_OBJC_METACLASS_$_NativeAdrenoMetalDevice` 和三个 ivar 符号。

## 插件侧调用 ABI（与 ufs186 同一约定）

头文件 `.github/addon/NativeAdrenoMetalABI.h`（纯 C，内核服务可直接 include；每个
artifact 里也复制了一份）：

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

能力位（`capabilities`）：

| 位 | 名字 | 含义 |
| --- | --- | --- |
| bit0 | `NAM_CAP_DEVICE` | 设备可用（插件今天唯一必需项） |
| bit1 | `NAM_CAP_BO_ALLOC` | BO 分配 |
| bit2 | `NAM_CAP_BO_MAP` | BO 映射 |
| bit3 | `NAM_CAP_SUBMIT` | 提交 |
| bit4 | `NAM_CAP_FENCE` | fence |
| bit5 | `NAM_CAP_QUEUE` | 队列 |

打开服务的约定（插件侧实现，`NativeAdrenoMetal.mm`）：

1. 优先用 Metal discovery 传进来的 port：`IOServiceOpen(port, mach_task_self(), 0, &conn)`，
   失败再试 `type 0x4147`（`NAM_OPEN_TYPE_PLUGIN`）；两次都失败就回退到按名字匹配。
2. `IOServiceMatching("IOAcceleratorES")` → 遍历，`IORegistryEntryCreateCFProperty(..., "MetalPluginName")`
   等于 `"NativeAdrenoMetal"` 的才用；若恰好只有一个 `IOAcceleratorES` 没有该属性，会带警告试它。
3. 设备对象持有 `io_connect_t`，`-dealloc` 里 `IOServiceClose`。

**容错**：插件先按首选形状（无输入、32 字节结构输出）调用；若内核 dispatch 只接受更小的
结构输出或只给 scalar，会依次退到 8/4 字节结构输出、8 字节输入、以及
`IOConnectCallScalarMethod`，并在日志里写明哪种形状成功。因此 ufs186 可以先落
selector 0/1 的骨架，再逐步扩到 32 字节结构，而不用同时改插件；**首选并请对齐的是
上表的 32 字节结构**。

**给 ufs186 的内核侧要点**：

- 在 `IOAcceleratorES` 上发布 `MetalPluginName="NativeAdrenoMetal"`、
  `MetalPluginClassName="NativeAdrenoMetalDevice"`（`package/GpuProbe.cpp` 的 `metal()`
  已经是这个写法，可直接照搬）。
- `newUserClient` 接受 type 0（owner）或 `0x4147`（插件），插件两种都会试；被拒绝时
  返回的 kr 会进插件日志。
- external method dispatch 表：selector 0/1，建议
  `checkStructureOutputSize = sizeof(nam_abi_reply)`（32）、输入 0；若先做最小版本，
  用 8 字节输出或 scalar 也能被插件接受（见容错），但请以 32 字节为目标。
- 插件只读这两个 selector，不写属性、不改内核状态；失败一律 nil，不影响原厂软件渲染。

## 无服务时返回 nil 的证据（宿主自检）

CI 在 macOS runner 上用 `-DNAM_HOST_TEST` 把同一份源码编成宿主二进制（`NSObject`
顶替 Metal 私有的 `_MTLDevice`），真实调用 IOKit，因为 runner 上没有
`IOAcceleratorES` 服务，`-initWithAcceleratorPort:` 必须返回 nil：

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

步骤带 `pipefail`，自检失败会让 job 变红，不再有假绿。

## MTLDevice 骨架覆盖面

`NativeAdrenoMetalDevice`（`_MTLDevice` 子类）目前提供：

- `name` → `"IN2020 A650"`；`registryID` → `0x1A6500001`；`isLowPower`/`hasUnifiedMemory`
  → YES，`isHeadless`/`isRemovable` → NO。
- `supportsFamily:` → `MTLGPUFamilyApple1..Apple6`（1001..1006）为 YES，其余 NO。
  注意参考实现（`NativeMetalWithhold`）默认为 `apple-families` 时是**否掉** Apple
  family 的，这里报 Apple6 是骨架占位，只是为了让 CoreAnimation 走进 GPU 路径；
  接 metal2vulkan 时要按参考实现的做法处理。
- 其余查询（`supportsFeatureSet:`、`supportsTextureSampleCount:`、
  `recommendedMaxWorkingSetSize`、`currentAllocatedSize`、
  `areProgrammableSamplePositionsSupported`）返回 NO/0。
- 分配与编译入口（`newCommandQueue`、`newBufferWithLength:options:`、
  `newTextureWithDescriptor:`、`newDefaultLibrary`、
  `newLibraryWithSource:options:error:`、`newRenderPipelineStateWithDescriptor:error:`、
  `newComputePipelineStateWithFunction:error:`）返回 nil，`error` 填一条
  `NativeAdrenoMetal` domain 的错误说明。

未实现的 selector 仍会走原厂的 unrecognized 路径，所以这份骨架还不能当产品插件用；
它是给"内核 ABI 通了之后"的下一步留的插槽。

## 已知边界

- **设备路径未在真机验证**：CI 的 runner 没有内核服务，成功路径（返回非 nil 设备）
  只经过编译与代码审查，没上机跑过；本轮按要求不上机。
- arm64e 切片按 `-target arm64e-apple-ios16.5` 构建，指针认证 ABI 版本用 clang 默认；
  16.5 用户态到底要 arm64 还是 arm64e（或 ABI v0/v1）需要在设备上验证，两个切片都会
  产出，验证时再定。
- 插件报告 Apple6 family 只是占位（见上）。
- 仓库既有的 `Device documentation` 检查在本分支和 `ufs52b-dev` 上同样失败，与本次
  改动无关；`gpu-addon-ios16` 自身是 success。

## 下一步

1. 内核 worker（ufs186）按上面的 ABI 落 selector 0/1（32 字节结构、能力位
   `NAM_CAP_DEVICE`），并把 `newUserClient` 的 type 0 / `0x4147` 定下来；设备侧接入后
   插件日志应出现 `device up: abi=1 caps=…`。
2. 设备对象接 `NativeAdrenoUserClient` 的后续 selector（BO 分配/映射/提交/fence/queue），
   按 `NAM_CAP_*` 能力位逐项启用，不支持的调用返回错误而不是 nil 崩。
3. metal2vulkan/Turnip 的实现替换 MTLDevice 骨架方法；`libvulkan_freedreno.dylib` 与
   运行时按参考 `build-adreno-metal-plugin.py` 的顺序各自 4 KiB 页签名后再签 bundle。
4. 镜像侧按 `make-gpu-addon.py --publish build/gpuaddon.bin` 生成
   `addons/NativeAdrenoMetal.bundle`，payload 带 `--gpu-addon` / `--owner-trust-cache`，
   启动参数 `gpu-addon=1`；真机验证按"设备发现 → 客户端连接 → pipeline → 渲染 →
   呈现"分开记录。
