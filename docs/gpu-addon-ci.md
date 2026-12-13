# iOS 16.5（xnu-8796）GPU 用户态 addon：CI、ABI 与 payload 产物

- **状态**：CI 全绿（run [49152552458](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49152552458)），
  一次运行产出 arm64 与 arm64e 两个 `NativeAdrenoMetal.bundle`（iOS 16.5 deployment
  target、4 KiB 页 ad-hoc 签名），并额外打成一个 payload 可直接消费的
  `NativeAdrenoMetal-gpuaddon-ios16.5.tar.gz`（两 bundle + `manifest.json` 的
  cdhash/sha256/文件列表/Info.plist 摘要）。内核侧 ufs186 已在实机发布
  `IOAcceleratorES`（`MetalPluginName` 可读），插件保持
  `-initWithAcceleratorPort:` 打开服务、selector 0/1、失败安全返回 nil。本轮不改内核、
  不刷机。
- **分支**：`gpu-ios16-ci`（基于 `ufs52b-dev`，主分支未动）。
- **文件**：
  - `.github/workflows/gpu-addon-ios16.yml`（build 矩阵 arm64/arm64e + package job）
  - `.github/addon/NativeAdrenoMetalABI.h`（插件↔内核 ABI，ufs187 直接取用）
  - `.github/addon/NativeAdrenoMetal.mm`（插件入口、IOKit 探测、MTLDevice 骨架）
  - `.github/addon/Info.plist`（`MetalPluginClassName=NativeAdrenoMetalDevice`）
  - `.github/addon/build.sh`（单切片编译 + 签名 + 打包）
  - `.github/addon/package-addon.py`（两切片 → payload tar.gz + manifest，含校验）
  - `.github/addon/test-nil.sh`、`.github/addon/tests/nil_test.mm`（宿主 nil 自检）

## Run、artifact 与下载命令

| 项 | 值 |
| --- | --- |
| run | [49152552458](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49152552458)（`push`，commit `26e1feb`，**success**） |
| job | [build (arm64) · 21 s](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49152552458/job/151202541486) / [build (arm64e) · 25 s](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49152552458/job/151202541879) / [package · 10 s](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49152552458/job/151204420810) |
| payload artifact | **`NativeAdrenoMetal-gpuaddon-ios16.5`**（id `16692592520`，54 148 B） |
| 单切片 artifact | `NativeAdrenoMetal.bundle-ios16.5-arm64`（id `16691513977`，72 931 B）<br>`NativeAdrenoMetal.bundle-ios16.5-arm64e`（id `16692107902`，73 257 B） |

取回命令：

```sh
# payload 用这一个：两个 bundle + manifest.json + cdhashes.txt + UNPACK.md
gh run download 49152552458 -R github.com/zhangp996/UniXNU-instantnoodlep \
  -n NativeAdrenoMetal-gpuaddon-ios16.5

# 只要单个切片（含 build log、dSYM、per-arch manifest）
gh run download 49152552458 -R github.com/zhangp996/UniXNU-instantnoodlep \
  -n NativeAdrenoMetal.bundle-ios16.5-arm64
```

## payload 包内容

```
NativeAdrenoMetal-gpuaddon-ios16.5.tar.gz       25 905 B
sha256 f092cfcd2ef25f3a21f32df2ea3e28cfaba6e9333f64df8a9faf61f8d5bdb3c3
└── NativeAdrenoMetal-gpuaddon-ios16.5/
    ├── arm64/NativeAdrenoMetal.bundle/      Info.plist + NativeAdrenoMetal + _CodeSignature
    ├── arm64e/NativeAdrenoMetal.bundle/     同上（cpusubtype 0x80000002）
    ├── manifest.json                        每切片的 cdhash/sha256/文件列表/Info.plist 摘要
    ├── cdhashes.txt                         AMFI 用的 CDHash 清单（20 字节与 32 字节）
    ├── NativeAdrenoMetalABI.h               插件↔内核 selector 0/1 约定
    ├── UNPACK.md                            解压、装载、校验说明
    └── SHA256SUMS                           以上所有文件的 sha256
```

`manifest.json` 关键字段（完整内容见 artifact）：

```json
{
  "format": 1, "name": "NativeAdrenoMetal", "bundle_name": "NativeAdrenoMetal.bundle",
  "metal_plugin_name": "NativeAdrenoMetal", "metal_plugin_class": "NativeAdrenoMetalDevice",
  "ios_deployment_target": "16.5",
  "kernel_abi": {"version_selector": 0, "capabilities_selector": 1, "abi_version": 1,
                 "reply_size": 32, "header": "NativeAdrenoMetalABI.h", "open_types": [0, 16711]},
  "source": {"repository": "zhangp996/UniXNU-instantnoodlep", "branch": "gpu-ios16-ci",
             "commit": "26e1feb69adc83440e295b5df427de82d172cf57",
             "run": "49152552458"},
  "architectures": {
    "arm64":  {"bundle": "arm64/NativeAdrenoMetal.bundle",
               "cdhash": "e7391fa428a8bcd65c02a5643f88d34735fc4e60",
               "cdhash_full": "e7391fa4…7809291",
               "sha256": {"executable": "8b7e3c26…b40e623107",
                          "info_plist": "c0c94302…5c8f6ec94e"},
               "executable_bytes": 109888, "minos": "16.5", "sdk": "18.5",
               "files": [...], "info_plist": {...}},
    "arm64e": {"bundle": "arm64e/NativeAdrenoMetal.bundle",
               "cdhash": "a4e3e1a5f1e9b3e6171b21a5b540a7730e8ee862",
               "sha256": {"executable": "21f22734…373b8c04e8", …}, …}
  }
}
```

`cdhashes.txt`：

```
# arch  cdhash(20B, AMFI)  cdhash_full(32B sha256)
arm64   e7391fa428a8bcd65c02a5643f88d34735fc4e60  e7391fa428a8bcd65c02a5643f88d34735fc4e60e4c7e85903def6dca7809291
arm64e  a4e3e1a5f1e9b3e6171b21a5b540a7730e8ee862  a4e3e1a5f1e9b3e6171b21a5b540a7730e8ee862ddfaffdd4c4b27e2772e3af5
```

`package-addon.py` 在打包前会校验：两切片都在、`lipo -archs` 与目录一致、
`codesign --verify --strict` 通过、`LC_BUILD_VERSION minos=16.5`、Info.plist 的
`MetalPluginName`/`MetalPluginClassName` 正确、重新计算的 sha256 与 CDHash 与
per-arch manifest 一致；任一不符就让 job 变红，不会带着过期 cdhash 出货。

> Apple 链接器对同一份源码不保证逐字节可复现：`26e1feb` 只改了 CI 脚本与 workflow，
> 重建出的哈希/CDHash 与上一 run 不同。**payload 请用随包的 `manifest.json`/`cdhashes.txt`，
> 不要从文档抄。**

## 单切片证据（本 run）

| 项 | arm64 | arm64e |
| --- | --- | --- |
| 二进制 | 109 888 B | 109 888 B |
| `file` | `Mach-O 64-bit bundle arm64` | `Mach-O 64-bit bundle arm64e` |
| Mach-O 头 | magic `feedfacf`、cputype `0x0100000c`、cpusubtype `0`、filetype `8`（MH_BUNDLE） | 同左，cpusubtype `0x80000002` |
| `LC_BUILD_VERSION` | platform 2（iOS）、minos 16.5、sdk 18.5 | 同左 |
| `codesign` | ad-hoc、`Page size=4096`、`TeamIdentifier=not set`、13 项 Info.plist | 同左 |
| CDHash | `e7391fa428a8bcd65c02a5643f88d34735fc4e60` | `a4e3e1a5f1e9b3e6171b21a5b540a7730e8ee862` |
| 二进制 sha256 | `8b7e3c263ced52b4d7f10310dd3df05201f052f5fd4323ce885357b40e623107` | `21f2273410bc370f4678235089e9cfb520df28da7a21f301226bef373b8c04e8` |

Bundle 只有三项：`NativeAdrenoMetal`、`Info.plist`、`_CodeSignature/CodeResources`
（`build.sh` 用 `ls -A` 断言）。`Info.plist` 的 `MetalPluginName=NativeAdrenoMetal`、
`MetalPluginClassName=NSPrincipalClass=NativeAdrenoMetalDevice`、
`CFBundleExecutable=NativeAdrenoMetal`、`CFBundlePackageType=BNDL`、
`MinimumOSVersion=16.5`、`CFBundleSupportedPlatforms=[iPhoneOS]`。

## 装载约定（给 ufs187）

- 最终放到 Metal 查找路径由内核侧决定（`/Library/GPUBundles` 或
  `/System/Library/Extensions/NativeAdrenoMetal.bundle`）；本产物只提供 bundle 与 cdhash。
- 两个切片分开签名，按目标进程选一个装，不要合并成 fat。
- 信任用 `manifest.json` 对应切片的 `cdhash`（20 字节，AMFI CDHash）或 `cdhash_full`
  （32 字节 sha256 候选）。
- 内核服务已能发布 `MetalPluginName`/`MetalPluginClassName` 属性后，插件会匹配并
  `IOServiceOpen`；selector 0/1 还没实现前，插件会打印 `selector 0 (version): … kr=…`
  并返回 nil —— 这是预期路径，不是崩溃。cf. 宿主自检日志（见下）。

## Runner 与工具链

macos-13/14 已从 GitHub hosted runner 退役，按"有 iPhoneOS SDK"选定 `macos-15`
（arm64）。本 run 打印：`Xcode 16.4 Build version 16F6`、`iphoneos sdk 18.5`，
编译 `-target arm64-apple-ios16.5` / `arm64e-apple-ios16.5`，`LC_BUILD_VERSION`
的 `minos` 钉在 16.5，`sdk` 记 18.5。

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
bit2 `NAM_CAP_BO_MAP`、bit3 `NAM_CAP_SUBMIT`、bit4 `NAM_CAP_FENCE`、
bit5 `NAM_CAP_QUEUE`。

打开约定：

1. 优先用 Metal discovery 传进来的 port：`IOServiceOpen(port, mach_task_self(), 0, &conn)`，
   失败再试 `type 0x4147`（`NAM_OPEN_TYPE_PLUGIN`）；都失败回退按名字匹配。
2. `IOServiceMatching("IOAcceleratorES")` → 遍历，`MetalPluginName=="NativeAdrenoMetal"`
   的才用；唯一没有该属性的候选会带警告试一次。
3. 设备对象持有 `io_connect_t`，`-dealloc` 里 `IOServiceClose`。

容错：插件先按首选形状（无输入、32 字节结构输出）调用；内核 dispatch 若只接受更小的
结构输出或只给 scalar，会依次退到 8/4 字节结构输出、8 字节输入和
`IOConnectCallScalarMethod`，日志写明命中形状。因此 ufs187 可以先落 selector 0/1 骨架，
再逐步扩到 32 字节结构；首选并请对齐的是上表的 32 字节结构。

## 无服务时返回 nil 的证据（宿主自检）

CI 在 macOS runner 上用 `-DNAM_HOST_TEST` 把同一份源码编成宿主二进制（`NSObject`
顶替 Metal 私有的 `_MTLDevice`），真实调用 IOKit；runner 上没有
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

步骤带 `pipefail`，自检失败会让 job 变红，不会再有假绿。

## MTLDevice 骨架覆盖面

`NativeAdrenoMetalDevice`（`_MTLDevice` 子类）：`name="IN2020 A650"`、
`registryID=0x1A6500001`、`isLowPower`/`hasUnifiedMemory`=YES、
`isHeadless`/`isRemovable`=NO、`supportsFamily:` 对 Apple1..Apple6（1001..1006）为 YES；
其余查询返回 NO/0；`newCommandQueue`、`newBufferWithLength:options:`、
`newTextureWithDescriptor:`、`newDefaultLibrary`、
`newLibraryWithSource:options:error:`、`newRenderPipelineStateWithDescriptor:error:`、
`newComputePipelineStateWithFunction:error:` 返回 nil（error 里带
`NativeAdrenoMetal` domain 说明）。未实现的 selector 仍会走原厂 unrecognized 路径，
所以这份骨架还不能当产品插件用。

## 已知边界

- **设备路径未在真机验证**：CI 的 runner 没有内核服务，成功路径（返回非 nil 设备）
  只经过编译和宿主自检；本轮按要求不刷机。
- arm64e 切片按 `-target arm64e-apple-ios16.5` 构建，指针认证 ABI 版本用 clang 默认；
  16.5 用户态要 arm64 还是 arm64e（ABI v0/v1）需设备验证，两个切片都产出备用。
- `supportsFamily:` 报 Apple6 是骨架占位；参考实现的 `NativeMetalWithhold` 默认是否掉
  Apple family 的，接 metal2vulkan 时按参考处理。
- Apple 链接器非确定性：同源重建哈希会变，payload 以随包 manifest 为准。
- 仓库既有 `Device documentation` 检查在本分支和 `ufs52b-dev` 上同样失败，与本次无关；
  `gpu-addon-ios16` 自身 success。

## 下一步

1. 内核侧（ufs187）落 selector 0/1（32 字节结构、`NAM_CAP_DEVICE`）并定 `newUserClient`
   的 type 0 / `0x4147`；设备上插件日志应出现 `device up: abi=1 caps=…`。
2. 设备对象接 `NativeAdrenoUserClient` 后续 selector（BO 分配/映射/提交/fence/queue），
   按 `NAM_CAP_*` 逐项启用，不支持的调用返回错误而不是崩。
3. metal2vulkan/Turnip 替换 MTLDevice 骨架方法；`libvulkan_freedreno.dylib` 与运行时按
   参考 `build-adreno-metal-plugin.py` 顺序各自 4 KiB 页签名后再签 bundle。
4. 镜像侧 `make-gpu-addon.py --publish build/gpuaddon.bin` 生成
   `addons/NativeAdrenoMetal.bundle`，payload 带 `--gpu-addon` / `--owner-trust-cache`，
   启动参数 `gpu-addon=1`；真机按"发现 → 连接 → pipeline → 渲染 → 呈现"分开记录。
