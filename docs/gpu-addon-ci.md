# iOS 16.5（xnu-8796）GPU 用户态 addon：CI、ABI 与 payload 产物

- **状态**：CI 全绿（run [49154073427](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49154073427)）。
  一次运行产出：arm64 与 arm64e 两个 `NativeAdrenoMetal.bundle`、一个 arm64
  `in2020-gputest` 探测程序 + 它的 launchd plist，并打成 payload 可直接消费的
  `NativeAdrenoMetal-gpuaddon-ios16.5.tar.gz`（manifest.json 里三者的 cdhash/sha256/arch 齐全）。
  内核侧 ufs186/187 已发布 `IOAcceleratorES`（`MetalPluginName` 可读）、addon mount 与
  trust accepted=1，但没有插件 open —— 这正是 gputest 要回答的问题：Metal 客户端一跑
  `MTLCreateSystemDefaultDevice()`，插件发现就会被触发。本轮不改内核、不刷机。
- **分支**：`gpu-ios16-ci`（基于 `ufs52b-dev`，主分支未动）。
- **文件**：
  - `.github/workflows/gpu-addon-ios16.yml`（build 矩阵 arm64/arm64e + gputest + package）
  - `.github/addon/NativeAdrenoMetalABI.h`（插件↔内核 ABI，ufs187 直接取用）
  - `.github/addon/NativeAdrenoMetal.mm`（插件入口、IOKit 探测、MTLDevice 骨架）
  - `.github/addon/Info.plist`（`MetalPluginClassName=NativeAdrenoMetalDevice`）
  - `.github/addon/build.sh`（单切片编译 + 签名 + 打包）
  - `.github/addon/gputest/in2020-gputest.mm`、`in2020-gputest.plist`（探测程序 + launchd 作业）
  - `.github/addon/build-gputest.sh`（签名 + cdhash/sha256 + plist 校验）
  - `.github/addon/package-addon.py`（三件产物 → payload tar.gz + manifest）
  - `.github/addon/test-nil.sh`、`.github/addon/tests/nil_test.mm`（宿主 nil 自检）

## Run、artifact 与下载命令

| 项 | 值 |
| --- | --- |
| run | [49154073427](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49154073427)（`push`，commit `a66ae11`，**success**） |
| job | [build (arm64)](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49154073427/job/151207401979) / [build (arm64e)](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49154073427/job/151207402007) / [gputest (arm64)](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49154073427/job/151207401647) / [package](https://github.com/zhangp996/UniXNU-instantnoodlep/actions/runs/49154073427/job/151207588160) |
| payload artifact | **`NativeAdrenoMetal-gpuaddon-ios16.5`**（id `16692044921`，90 880 B） |
| 其它 artifact | `NativeAdrenoMetal.bundle-ios16.5-arm64`（id `16693181720`，72 937 B）<br>`NativeAdrenoMetal.bundle-ios16.5-arm64e`（id `16693201633`，73 260 B）<br>`in2020-gputest-ios16.5-arm64`（id `16693106684`，22 689 B） |

```sh
# payload 用这一个：两 bundle + gputest + daemon plist + manifest.json
gh run download 49154073427 -R github.com/zhangp996/UniXNU-instantnoodlep \
  -n NativeAdrenoMetal-gpuaddon-ios16.5

# 单件（含 build log、dSYM、各自的 manifest）
gh run download 49154073427 -R github.com/zhangp996/UniXNU-instantnoodlep \
  -n in2020-gputest-ios16.5-arm64
```

## payload 包内容

```
NativeAdrenoMetal-gpuaddon-ios16.5.tar.gz       44 131 B
sha256 10bfea4965530347dd99709a7bbb6763c16025c3e88c360dd31842afc396af46
└── NativeAdrenoMetal-gpuaddon-ios16.5/         14 个文件
    ├── arm64/NativeAdrenoMetal.bundle/        Info.plist + NativeAdrenoMetal + _CodeSignature
    ├── arm64e/NativeAdrenoMetal.bundle/       同上（cpusubtype 0x80000002）
    ├── bin/in2020-gputest                     arm64 探测程序（88 192 B，canonical 路径）
    ├── daemons/in2020-gputest                 同一份签名二进制（同 cdhash），按 daemons 目录投放用
    ├── daemons/in2020-gputest.plist           launchd 作业（RunAtLoad，日志见下）
    ├── manifest.json                          三者 cdhash/sha256/arch/文件列表/Info.plist 摘要
    ├── cdhashes.txt                           AMFI 用的 CDHash 清单（20 字节与 32 字节）
    ├── NativeAdrenoMetalABI.h                 插件↔内核 selector 0/1 约定
    ├── UNPACK.md                              解压、装载、校验说明
    └── SHA256SUMS                             以上所有文件的 sha256
```

`manifest.json` 顶层为 `architectures{arm64,arm64e}` + `gputest` + `kernel_abi` +
`source{commit,run,run_url}`；`gputest` 段：

```json
{
  "architecture": "arm64",
  "bin": "bin/in2020-gputest",
  "daemons_binary": "daemons/in2020-gputest",
  "daemon_plist": "daemons/in2020-gputest.plist",
  "cdhash": "8c5213c2361eeeb1091b1073c4ee6d6e0db7988f",
  "cdhash_full": "8c5213c2361eeeb1091b1073c4ee6d6e0db7988f5a86062b48661971859e8ad5",
  "sha256": {"executable": "c0244ebd…b81b27221", "daemon_plist": "1584bd34…f0fce5ffb"},
  "executable_bytes": 88192, "minos": "16.5", "sdk": "18.5",
  "label": "org.blu-sharky.in2020-gputest",
  "program": "/private/var/ngpu/bin/in2020-gputest",
  "log": "/var/log/in2020-gputest.log",
  "output_prefix": "[in2020-gputest]"
}
```

`cdhashes.txt`（AMFI 追加 trust 用）：

```
# entry  cdhash(20B, AMFI)  cdhash_full(32B sha256)
arm64    162fb036c1c570dd3aa18883c99f546c40957707  162fb036c1c570dd3aa18883c99f546c40957707ccb8003a75b14f79c4270e01
arm64e   85f989952892c8487c99605c7135c5e473a19c14  85f989952892c8487c99605c7135c5e473a19c14b6de493a7ce777d52edad0ab
gputest  8c5213c2361eeeb1091b1073c4ee6d6e0db7988f  8c5213c2361eeeb1091b1073c4ee6d6e0db7988f5a86062b48661971859e8ad5
```

> Apple 链接器不保证逐字节可复现：每次重建 bundle/gputest 的 cdhash 都会变。
> **payload 以随包 manifest.json / cdhashes.txt 为准**，不要从文档抄哈希。

## in2020-gputest

- 二进制：arm64、`MH_EXECUTE`、`LC_BUILD_VERSION minos 16.5 / sdk 18.5`、
  ad-hoc 签名（`Page size=4096`、`Info.plist=not bound`、`Sealed Resources=none`），
  链接 Foundation + Metal（`otool -L` 可见 `/System/Library/Frameworks/Metal.framework/Metal`）。
- 跑法：launchd 按 `daemons/in2020-gputest.plist` 在启动时执行
  `/private/var/ngpu/bin/in2020-gputest`，stdout/stderr 都写
  `/var/log/in2020-gputest.log`；手动执行同一条命令即可在串口看到同样输出。
  `daemons/in2020-gputest` 是 `bin/` 下同一份签名文件（同 cdhash），给按 daemons
  目录整体投放的流程用，plist 的 ProgramArguments 仍指向 `bin/`。
- 它做什么：`MTLCreateSystemDefaultDevice()`（**这一步触发插件发现**）→ 打印 device 的
  class/name/registryID/`conformsToProtocol(MTLDevice)`/Apple6/Apple7/Common1/Common2 →
  `MTLCopyAllDevices()`（iOS 上打印 not available）→ `[device newCommandQueue]` →
  用 MSL 源码 `newLibraryWithSource:options:error:` → `newFunctionWithName:` →
  `newComputePipelineStateWithFunction:error:`；输出 `setvbuf(stdout, _IONBF)` 且每行
  `fflush`，即时可见。
- 输出格式：每行前缀 `[in2020-gputest] `，最后一行固定 `[in2020-gputest] done rc=N`：

```
[in2020-gputest] start pid=123 uid=0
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

（骨架期的预期形状；device 为 nil 时 rc=1，并在上面几行提示去看
`[NativeAdrenoMetal]` 行 —— 插件自己的日志落在同一文件里。）

`build-gputest.sh` 打包前校验：`lipo -archs = arm64`、`codesign --verify --strict`、
`LC_BUILD_VERSION minos=16.5`、plist 的 Label/ProgramArguments/RunAtLoad/两条日志路径，
并把 cdhash、cdhash_full、sha256 写进 `addon-manifest.json`。

## 单切片证据（本 run）

| 项 | arm64 | arm64e | gputest |
| --- | --- | --- | --- |
| 二进制 | 109 888 B | 109 888 B | 88 192 B |
| `file` | `Mach-O 64-bit bundle arm64` | `Mach-O 64-bit bundle arm64e` | `Mach-O 64-bit executable arm64` |
| CDHash | `162fb036c1c570dd3aa18883c99f546c40957707` | `85f989952892c8487c99605c7135c5e473a19c14` | `8c5213c2361eeeb1091b1073c4ee6d6e0db7988f` |
| 二进制 sha256 | `b98365b02d22c63b93a7922d527a6de5a03365e856f028a0e85df41db63f3d95` | `e1596ee1424d9eb4cff28ba34e6c25c742523f94670a04a5f2999710589b813b` | `c0244ebd3fdcbce535430f03e68dfc0b794e0d5648faea6287acb21f81b27221` |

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
- gputest 是 arm64 `MH_EXECUTE`，需要内核侧把它的 CDHash 加进 owner trust cache；
  若镜像的 sandbox grant 列表按进程名放行（`NativeSandboxGrantProcess`），
  `in2020-gputest` 也要在其中，否则 IOKit 打开会被拒 —— 这类决定和改动在 ufs187 侧。
- 不能保证 daemon 一定能在 Metal 之前跑到：`RunAtLoad` 在 launchd 早期执行，GPU
  服务/驱动可能还没就绪，rc=1 且日志是 no matching service 就手动再跑一次。
- arm64e 切片按 `-target arm64e-apple-ios16.5` 构建，指针认证 ABI 用 clang 默认；
  16.5 用户态要 arm64 还是 arm64e 需设备验证。
- Apple 链接器非确定性：同源重建哈希会变，payload 以随包 manifest 为准。
- 仓库既有 `Device documentation` 检查在本分支和 `ufs52b-dev` 上同样失败，与本次无关；
  `gpu-addon-ios16` 自身 success。

## 下一步

1. 内核侧把 `manifest.json.gputest.cdhash` 加进 owner trust cache，把
   `bin/in2020-gputest`（或 `daemons/` 下同一份副本）与 `daemons/in2020-gputest.plist`
   放进 addon payload，启动后看 `/var/log/in2020-gputest.log`。
2. 如果日志里 `MTLCreateSystemDefaultDevice: nil` 且没有任何 `[NativeAdrenoMetal]` 行，
   说明 Metal 根本走到发现（accelerator 的 `MetalPluginName` 或 bundle 路径不对）；
   有 `[NativeAdrenoMetal]` 行则按它的 kr 定位 selector 0/1。
3. ufs187 落 selector 0/1（32 字节结构、`NAM_CAP_DEVICE`）后，gputest 应打印
   `device` + `class: NativeAdrenoMetalDevice`，随后 `newCommandQueue`/pipeline 的 nil
   才是骨架的正常答复。
4. 之后接 `NativeAdrenoUserClient` 后续 selector 与 metal2vulkan/Turnip；`libvulkan_freedreno.dylib`
   与运行时按参考顺序各自 4 KiB 页签名后再签 bundle。
5. 镜像侧 `make-gpu-addon.py --publish build/gpuaddon.bin` 生成
   `addons/NativeAdrenoMetal.bundle`，payload 带 `--gpu-addon` / `--owner-trust-cache`。
