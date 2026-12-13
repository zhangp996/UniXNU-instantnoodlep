# DarwinBoot kext 注入设计（item 15 阶段 0）

`UNIXNU_LOADER_PROTOCOL` revision 2 / `UNIXNU_LOADER_KEXT` 的 loader 端实现与 XNU 接受路径。
本文件是阶段 0 的产物：只做情报与设计，未改任何 loader/内核代码，未构建镜像。

构建环境：WSL `/opt/in2020`（kernel 源 `out-ufs52y/feeds/xnu-f4caed5c`，XNU `8796.121.2`）。
设备仓库工作树：`/opt/in2020/ufs52b-dev`（zhangp996/UniXNU-instantnoodlep，HEAD `37ee591`）。
上位参照源码：`/opt/in2020/refs/DarwinBoot`（UniXNU/DarwinBoot，clone 后 HEAD `59fcf5d`）。

---

## 0. 结论（先看这一段）

1. **协议生产端已经完整实现**，消费端（loader）在上游和我们这里都没有实现。
   UniXNU 会 stage bundle、做 thin AArch64 `MH_KEXT_BUNDLE` 校验、按 revision 决定是否交出
   kext；DarwinBoot 的 `Boot()` 第一段就拒绝 `KextCount != 0`（`EFI_UNSUPPORTED`）。
2. **不存在“我们落后上游多少”的 kext 差距**。上游 DarwinBoot HEAD `59fcf5d` 就是我们 pin 的
   revision，它也只有同一句拒绝，没有任何 kext 代码路径；`docs/drivers/kexts.md` 明文写着
   “The shipped DarwinBoot ... refuses a request with staged kexts”。我们的 loader 反而是另一个
   （sheng）变体，和上游差 819 行，但差异是内存布局/reclaim，与 kext 无关。
3. **真正的卡点不是协议，而是“谁做链接”**。我们的内核由 XNU 源码 + 原 kernelcache 预链接而成，
   内核里没有链接器（`libkern/kxld` 不参与内核构建），iOS 运行期 kext 加载路径也不可用
   （已有观测：`requests to user space are disabled`）。所以裸 `MH_KEXT_BUNDLE` 直接交给 XNU
   是不能被消费的，必须先变成“已链接的 kext collection”。
4. **XNU 里有一条现成的、可从 loader 驱动的接受通道**：macOS 的 AuxKC。
   内核从 ADT `/chosen/memory-map` 的 `AuxKC` / `AuxKC-mach_header` 两个物理范围拿 mach header，
   校验 `_BootKCID` 后 `OSKext::addKextsFromKextCollection()` 注册 kext。这条路径在本内核里是
   完整编译进去的，只是触发点挂在 kextd（用户态）上，需要一个小补丁改成开机 eager 加载。
5. **推荐主线**：loader 做 rev2 传输 + 校验 + 放置（L1），kext 的链接在**编译期**由
   `XnuPrelink` 扩展成 `KextPrelink` 产出独立 KC（L2），内核侧用 AuxKC 机制加一个小门控补丁
   eager 接受（L3）。这是把“不可能”拆成一个可验证的三段，每段都能单独上机/单独回滚。
6. 阶段 1 的最小验证**不需要先写完整链接器**：先用 codeless kext 打通“loader 接收 → 内核注册”，
   再用自包含（无外部符号）的最小 `MH_KEXT_BUNDLE` 打通“代码被加载/start 被调用”，
   最后才把 `KextPrelink` 的符号解析/重定位接上。详见 §5。

需要你确认的点在 §7。

---

## 1. 情报

### 1.1 协议定义（权威来源）

`/opt/in2020/UniXNU/package/UniXNUPkg/Include/Protocol/UniXNULoader.h`

```c
#define UNIXNU_LOADER_PROTOCOL_GUID \
  { 0x0f0a492e, 0x5a6a, 0x49f6, { 0xa1, 0xbf, 0x74, 0x3c, 0x87, 0xab, 0x1c, 0xfe } }

#define UNIXNU_LOADER_REVISION_1  0x00010000   // 行 19
#define UNIXNU_LOADER_REVISION    0x00020000   // 行 20：revision 2

typedef struct {                              // 行 29-35
  CONST CHAR16  *BundlePath;
  CONST CHAR16  *PlistPath;       // 源卷上的绝对路径
  CONST CHAR16  *ExecutablePath;  // codeless kext 为 NULL
  CONST VOID    *InfoPlist;
  UINTN         InfoPlistSize;
  CONST VOID    *Executable;      // codeless kext 为 NULL
  UINTN         ExecutableSize;
} UNIXNU_LOADER_KEXT;

typedef struct {                              // 行 39-52
  EFI_HANDLE    Volume;
  CONST CHAR16  *KernelPath;
  CONST CHAR16  *BootArgs;
  VOID          *DeviceTree;      // 有 dtb 时是打过补丁的 FDT
  UINTN         DeviceTreeSize;
  VOID          *Ramdisk;
  UINTN         RamdiskSize;
  // revision 2 tail：revision 1 loader 只会收到没有任何 kext 的 request
  CONST UNIXNU_LOADER_KEXT  *Kexts;
  UINTN                     KextCount;
} UNIXNU_LOADER_BOOT_REQUEST;
```

语义（头文件注释 + `docs/drivers/kexts.md`）：

- 传过去的**是未修改的 bundle 文件**（plist + executable），不代表签名有效、也不代表能加载。
  “The loader must validate metadata, dependencies, ABI and its vendor's boot policy.”
- 缓冲区属于 UniXNU，只在 `Boot()` 调用期间有效。
- `Revision` 是 loader 自报的能力，不是请求的版本；rev2 loader 必须能处理 `Kexts/KextCount`。

### 1.2 生产端（UniXNU）调用点与校验

`package/UniXNUPkg/Library/UniXNULib/Boot.c`：

| 行 | 内容 |
| --- | --- |
| 53-66 | `LocateProtocol`；revision 只接受 `REVISION_1`/`REVISION`，`Boot == NULL` 拒绝 |
| 71-75 | `UniXNUStageKexts()`：读 plist/executable 到内存 |
| 76-80 | `KextCount != 0 && Revision == REVISION_1` → `loader revision 1 cannot accept kexts` |
| 82-92 | 填 `Request.Kexts/KextCount`，日志 `xnu: handing off %u staged kext(s) to loader`，调用 `Loader->Boot` |

`package/UniXNUPkg/Library/UniXNULib/Kext.c`：

| 行 | 内容 |
| --- | --- |
| 12-70 | `KextImageValid()`：magic `0xfeedfacf`、cputype `0x0100000c`、filetype `11`、subtype 0/2、load command 链完整 |
| 100-207 | `UniXNUStageKexts()`：kit kexts 在前、entry kexts 在后；重复 bundle、空 plist、非法路径均拒绝 |
| 195-201 | 上面那套 thin AArch64 校验，失败日志 `invalid AArch64 MH_KEXT_BUNDLE; boot refused` |
| 202 | 成功日志 `kext %s: staged (%u plist, %u executable bytes)` |

配置：`Config.c:654/1003/1201`（`[[kext]]` / `[[entry.kext]]`），
测试夹具 `package/Scripts/kext-fixtures.py` 已经能生成合成的 plist+`MH_KEXT_BUNDLE`（含 v1/v2、
missing-loader、bad-image、truncated-command、empty-plist 等 14 个变体），阶段 1 可直接复用。

### 1.3 上游 DarwinBoot 现状

- `components.toml:61-77` pin 的是 `https://github.com/UniXNU/DarwinBoot.git` @
  `59fcf5d493a579d1a8a81b758a06686ff23f3910`；今天 clone 上游 `main` 的 HEAD 仍是 `59fcf5d`
  （`pr/sheng-r16-memory-reclaim` 之后没有更新），所以 **pin 与上游 HEAD 一致**。
- `DarwinBootPkg/Driver/DarwinBoot.c` 共 1483 行，全文只有一处 kext 相关代码：

  ```c
  // 行 1010-1014
  if ((Request->KextCount != 0) || (Request->DeviceTree != NULL) || (Request->DeviceTreeSize != 0) ||
      (DarwinCurrentEl () != 4)) {
    Print (L"DARWINBOOT: unsupported inputs or exception level; firmware retained\n");
    return EFI_UNSUPPORTED;
  }
  ```

  即：**上游没有实现 loader 侧 kext 注入**，连 `UNIXNU_LOADER_KEXT` 都没 include 使用。
  `Test/Validation.c:66-90` 是协议自测（`KextCount = 1` 期望被拒），`docs/drivers/kexts.md`
  也把“refuses staged kexts”写成 shipped 行为。
- `UniXNU` 仓库相对 `origin/main` 是 **ahead 12 / behind 4**，那 4 个落后 commit 是 AMFI profile、
  porting record、component pin，与 kext 无关。`UniXNU/drivers/DarwinBoot` 是 **sheng 变体**
  （768 行，与上游 819 行 diff），git 历史：`c794b7d` “track the vendored sheng DarwinBoot source
  as regular files”。

### 1.4 我们实际在跑的 loader

来源：`/opt/in2020/UniXNU/drivers/DarwinBoot/DarwinBootPkg/Driver/DarwinBoot.c`
（构建时被拷进 Mu-Silicium 树，`uefi-instantnoodlep/Platforms/OnePlus/instantnoodlepPkg/instantnoodlep.dsc:102`
编译 `DarwinBootPkg/Driver/DarwinBoot.inf`；`board.toml` 的 `loader = "firmware"`，没有任何 `[[driver]]`）。

- 768 行；自己读 `kernel.macho`（上限 128 MiB）、`kernel.macho.adt`、`kernel.macho.trustcache`、
  `kernel.macho.gpuaddon`；用 `AllocateWindow()` 按 ADT 的 `window` 值找一个物理窗口。
- 协议安装：行 738 `STATIC UNIXNU_LOADER_PROTOCOL mLoader = { UNIXNU_LOADER_REVISION, Boot };`
  启动打印 `DARWINBOOT: loader v2 installed EL%u` —— **自称 rev2，但行 518 拒绝 kext**：

  ```c
  // 行 518-521
  if ((Request->KextCount != 0) || (Request->DeviceTree != NULL) || (Request->DeviceTreeSize != 0) ||
      (DarwinCurrentEl () != 4)) { ... return EFI_UNSUPPORTED; }
  ```

- ADT 处理是“占位符原地回填”模型：`AdtNode()`（行 197-286）遍历 FDT，在 `/chosen/memory-map`
  下找 `RAMDisk`/`PackedRAMDisk`（233-235）、`TrustCache`（242）、`GpuAddon`（246）等属性，
  记下属性值在树内的偏移，分配窗口后把 `{paddr, length}` 写进去（行 646-660）。ADT 占位符由
  `UniXNU/scripts/unixnu/devicetree.py:386-390` 生成：
  `RAMDisk/PackedRAMDisk`、`TrustCache`、`GpuAddon`、`RootPolicies` 各 16 字节。
  **这正是注入 AuxKC 最自然的扩展点**。
- 与上游的 819 行差异全部在内存窗口/reclaim/诊断绘制/`.adt` 读取方式，没有 kext 或 FDT 注入逻辑。

### 1.5 我们构建链的现状

- 设备仓库 `ufs52b-dev/kexts/` 是空目录，全仓库没有一条 `[[kext]]` / `[[entry.kext]]` 配置。
- payload：`out-ufs52y/.../payload/payload.img` 128 MiB FAT（`board.toml` 注释测得约 54 MiB 内容：
  `kernel.macho` 55,603,200 B + Data seed + trustcache + ADT + addon）。
- prelink roots（`board.toml:262-290`）含 `com.apple.iokit.IOMobileGraphicsFamily`，
  **不含 IOGraphicsFamily**。
- IPSW 源设备是 `d22ap`（iPhone10,3），`20F66`：
  - `kernelcache.decompressed` = 50,888,704 B；`grep -c IOGraphicsFamily` = **0**，
    `grep -c IOMobileGraphicsFamily` = **4**。→ 本机 kernelcache 里根本没有 IOGraphicsFamily 条目，
    XnuPrelink 自然选不出来（与 ufs122 的观测一致）。
  - `Cryptex1,SystemOS` 已在本地：`/opt/UniXNU/out/ipsw/20F66/096-04666-078.dmg`，
    2,726,297,600 B，sha256 `2279bf443856fcb6a3f00b1fa06a32ba02a66fdf6ab6b12019462c7498aafdd3`
    → 阶段 2 的 kext 来源确定，不需要再 fetch。

---

## 2. XNU 侧怎么“消费” kext（研究结论）

### 2.1 正常路径：只认 kernelcache 里的预链接条目

`libsa/bootstrap.cpp`：

| 行 | 内容 |
| --- | --- |
| 195-215 | `readStartupExtensions()`：`__PRELINK_INFO,__info` 非空 → `readPrelinkedExtensions(mh, KCKindPrimary)`；否则 `readBooterExtensions()`（老 mkext 路径，iOS 不用）。之后如果 `PE_get_kc_header(KCKindAuxiliary)` 非空，再 `readPrelinkedExtensions(akc_mh, KCKindAuxiliary)` |
| 250-300 | `readPrelinkedExtensions()`：反序列化 plist → 逐个 kext；AuxKC 额外做 `validateKCFileSetUUID` → `registerDeferredKextCollection` |
| 300-307 | 校验通过后把 plist 的 `_PrelinkKCID` 记成 `kernelcache_uuid` |

也就是说：**XNU 的 kext 全部来自“已经链接好、地址固定”的 collection**，它不做符号解析、
不做重定位、不做 vtable 修补。

### 2.2 内核里没有链接器

`libkern/kxld/Makefile` 开头原文：

> Note: this makefile is used only for the libkxld build alias. It is not part of the regular
> kernel build process.

`libkern/kxld/` 只被宿主工具 `libkxld` / `kext_tools` 使用（xcodebuild/clang + libtool 构建），
内核构建不引入它；内核里也没有任何 `kxld_*` 符号。运行期要把未链接的 `MH_KEXT_BUNDLE`
装进内核，等于要在 loader 或内核里重新实现 KXLD（符号解析 + arm64 重定位 + branch island +
C++ vtable 修补 + kmod_info 改写）。

### 2.3 运行期加载路径不可用（已有观测）

`display-handover.md` 记录：`OSKextLoadKextWithIdentifier` 报
“requests to user space are disabled”；`sLoadEnabled` 默认 true，但 kext 请求通道依赖
`OSKext::setKernelRequestsEnabled` + kextd（用户态），iOS 上没有 kextd。
另外 AMFI 会对未签名/未在 trust cache 中的 kext 拒绝。→ 运行期加载不是可行入口。

### 2.4 可复用的既有机制：AuxKC（关键发现）

`osfmk/arm64/arm_vm_init.c`：

| 行 | 内容 |
| --- | --- |
| 1285-1290 | `SecureDTLookupEntry(NULL, "chosen/memory-map", &memory_map)` |
| 1332-1366 | 读 `AuxKC`（`DTMemoryMapRange{paddr,length}`）和 `AuxKC-mach_header`；两者 paddr 非 0 时：`auxkc_mh = phystokv(header)`、`auxkc_base = phystokv(payload)`，要求 **`auxkc_base < segLOWEST`**，否则 `panic("auxkc_base not below segLOWEST")`；随后以 RWNX 映射整个 AuxKC |
| 1183-1215 | `arm_vm_auxkc_init()`：`segLOWESTAuxKC == segLOWEST`、`segHIGHESTROAuxKC == segHIGHESTNLEAuxKC`、`segHIGHESTAuxKC >= segHIGHESTROAuxKC` 等断言/panic |
| 2187 | 早期初始化时调用 `arm_vm_auxkc_init()` |

`libsa/bootstrap.cpp` + `libkern/c++/OSKext.cpp` 的校验/注册：

| 位置 | 内容 |
| --- | --- |
| `bootstrap.cpp:250-262` | AuxKC 的 plist 必须通过 `OSKext::validateKCFileSetUUID(infoDict, KCKindAuxiliary)` |
| `OSKext.cpp:13995-14015` | 校验：`kernelcache_uuid_valid` 且 plist 的 `_BootKCID`（`kPrelinkInfoBootKCIDKey`）**逐字节等于** boot KC 的 `_PrelinkKCID` |
| `bootstrap.cpp:262-268` | 校验通过后 `registerDeferredKextCollection(mh, parsedXML, KCKindAuxiliary)` —— 只登记，不加载 |
| `OSKext.cpp:13050-13115` | 真正加载发生在 `loadKextsAndKCsFromPlist()`（kextd 请求 `kKextRequestPredicateLoadKexts` 时）：`consumeDeferredKextCollection()` → `OSKext::addKextsFromKextCollection(akc_mh, infoDict, kPrelinkTextSegment, uuid, KCKindAuxiliary)` |
| `OSKext.cpp:13085-13095` | `#if !defined(VM_MAPPED_KEXTS)` 时要求 collection 带 receipt section（`kReceiptInfoSegment` / `kAuxKCReceiptSection`），否则 “missing receipt” 直接失败 |
| `OSKext.cpp:13598-13600` | 加载成功后记录 `auxkc_uuid` |

结论：**XNU 已经能消费“loader 放进内存 + ADT 描述”的 AuxKC**，唯一缺的是“谁在什么时候触发加载”。
把触发点从 kextd 改成开机时（boot-arg 门控）就是 L3 的全部内核改动，不需要内核链接器。

### 2.5 能不能“吃”外部 kext

| 输入形态 | XNU 能否直接用 | 说明 |
| --- | --- | --- |
| kernelcache 里的预链接 kext | 能 | 正常路径 |
| 独立 KB（Mach-O collection，已链接 + 固定地址） | 能（AuxKC 通道） | `__PRELINK_INFO,__info` + `__TEXT`/`__DATA` + kmod_info + receipt |
| codeless kext（只有 plist/personality） | 能（同一通道；KC 里只需 plist 条目） | 不产生代码，只贡献匹配元数据 |
| 裸 thin `MH_KEXT_BUNDLE`（未链接） | **不能** | 没有链接器；必须在 loader 或构建期变成上面两种形态 |

---

## 3. 方案对比（“谁做链接”）

| 方案 | 做法 | 改动面 | 工作量/风险 | 对 rev2 契约的忠实度 |
| --- | --- | --- | --- | --- |
| **A. loader 内 KXLD** | 把 XNU `libkern/kxld`（BSD/Apache 源码在树内）+ `libkern/kmod` 移植进 DarwinBoot（UEFI、无 libc、4 KiB 页），在 `Boot()` 里把 staged bundle 链到读到的 `kernel.macho` 上，再按 prelink 布局写入 | loader 大改 + 内核小改 | 最大：kxld 是宿主库（malloc/CF 依赖、测试基建），UEFI 化 + arm64 重定位 + vtable + branch island，估计 ≥3-5 周且难验证 | 最高（bundle 原样进，loader 注入代码） |
| **B. 编译期预链接 → 独立 KC**（推荐主线） | 扩展 `kits/XnuPrelink` 成 `KextPrelink`：在构建期把 kext 链到 `kernel.macho`，产出独立 Mach-O collection（`__PRELINK_INFO,__info` + kext 段 + `_BootKCID`），loader 只传输/校验/放置，内核走 AuxKC 通道 | 新工具 + loader 传输 + 内核小补丁 | 中：符号解析/重定位/pointer 表可离线验证（构建期就报错），不触碰启动路径稳定性 | 中：bundle 仍是 rev2 传入并校验，链接是“vendor 预链接”，和 macOS 的 aux KC 同构 |
| **C. 借已预链接的外部 kernelcache** | 找一份同 xnu-8796 且含 IOGraphicsFamily 的 kernelcache（iPad 等），用 `emit_prelink`/`fileset_emit` 的“按符号名 rebind”把它的 kext 段搬到我们的 kernel | 基本复用现有工具（`native_prelink.py:122 unique_kernel_binding` 已按符号名把 import site 改到本内核导出） | 小-中：需要一份带该 kext 的 20F66 kernelcache；ABI/依赖仍需核对 | 低（绕开 bundle），但最快拿到 IOGraphicsFamily 的可加载镜像 |
| **D. 源码并入内核** | Apple 开源仓库 `IOGraphics`（与 xnu-8796 同代 tag）按 `docs/drivers/xnu-drivers.md` 编成内置驱动 / late archive（项目已有 `NativeHidInput.late.o` 先例） | 只动内核链接输入 | 中：IOGraphicsFamily 源码约 3 万行 C++，需要适配 8796 头；不是 kext 注入 | 无（不满足 item 15 的命题，但能最短路径到 IODisplay） |

推荐组合：**B 为主线（满足 item 15），C 作为 IOGraphicsFamily 的加速验证，D 作为显示目标的兜底**。
阶段 1 先做 B 的传输链路（见 §5），链接器只做到最小自包含 kext，不一次吃 IOGraphicsFamily。

---

## 4. 推荐设计

### 4.1 数据流

```
payload / 配置卷
  ├─ kernel.macho (+ .adt + .trustcache + .gpuaddon)          ← 现状
  ├─ kernel.macho.kextkc   (KextPrelink 产出的 KC, 编译期生成) ← 新增
  └─ Kexts/In2020TestKext.kext/Contents/{Info.plist,MacOS/…}    ← 新增（staged bundle）
        │
UniXNULib.RunXnu ──rev2 Request{Kexts,KextCount}──▶ DarwinBoot.Boot()
        │                                             │ 1) 校验 bundle（thin arm64 MH_KEXT_BUNDLE）
        │                                             │ 2) 校验 KC 覆盖 bundle（bundle id + 代码哈希）
        │                                             │ 3) 分配 AuxKC 物理范围（低于内核最低段）
        │                                             │ 4) 回填 ADT /chosen/memory-map
        │                                             │    AuxKC / AuxKC-mach_header
        │                                             │ 5) 把 kernel 的 _PrelinkKCID 写进 KC 的 _BootKCID
        ▼                                             ▼
XNU arm_vm_init (AuxKC 映射) → KLDBootstrap::readStartupExtensions
    → validateKCFileSetUUID(_BootKCID) → [补丁] eager load
    → OSKext::addKextsFromKextCollection() → 注册/启动 kext
```

### 4.2 L1：loader 侧改动（DarwinBoot.c）

改动文件：`UniXNU/drivers/DarwinBoot/DarwinBootPkg/Driver/DarwinBoot.c`（sheng 变体）。

1. **去掉无条件拒绝**（行 518）：`KextCount` 从 reject 条件里移除；`DeviceTree` 仍按现状拒绝
   （我们读 `.adt` 文件，不用 `Request->DeviceTree`）。
2. **新增 `KextStage()`**（`Boot()` 里在 `ParseKernel` 之后调用）：
   - 参数校验：`KextCount <= 8`（窗口预算）、`Kexts != NULL`、每个 `BundlePath` 以 `.kext` 结尾、
     `PlistPath != NULL`、`InfoPlistSize != 0`。
   - 代码校验：沿用 `UniXNULib/Kext.c:KextImageValid()` 的同一套规则（magic/cputype/filetype/subtype
     /load command 链），**但错误码分开报**：`EFI_UNSUPPORTED`（形态对但本 loader 暂不支持链接）、
     `EFI_LOAD_ERROR`（非法镜像）、`EFI_COMPROMISED_DATA`（plist 与可执行文件不匹配）。
   - 逐 kext 日志（阶段 + 码）：`DARWINBOOT: kext[%u] %a: bundle=<path> plist=%u exec=%u state=<...>`
     以及最终 `DARWINBOOT: kext injection %s (%u kexts, kc=%u bytes, auxkc pa=0x%lx)`。
3. **读取预链接 collection**：`ReadFile(Root, KernelPath + ".kextkc")`（缺失时：只打日志并继续，
   保持“没有 kext 也能启动”的现状）。
4. **一致性校验（vendor boot policy）**：解析 KC 的 `__PRELINK_INFO,__info`，要求每个 staged bundle
   的 `CFBundleIdentifier` 在 KC 里存在、且 KC 里该条目的代码标识（CD hash / 尺寸）与 staged
   executable 一致；不一致 → 拒绝并报 `kext <id>: not covered by prelinked collection`。
   这是把 rev2 的“loader 必须校验 ABI 与 boot policy”落到实处，也防止 payload 里的 bundle 与 KC 不同步。
5. **内存放置**：给 AuxKC 单独分配一段**低于内核最低段**的物理页（`AllocatePages(AllocateAddress, …)`
   在 `AllocateWindow()` 找到的大空闲 run 内、`Address` 之下选址；不足则回退到 run 顶部下方）。
   `_BootKCID` 在放置前从 `kernel.macho` 的 `__PRELINK_INFO` 里取出填进 KC（loader 同时持有两份 blob，
   这是最便宜的匹配点，省掉一个内核补丁）。注意 `auxkc_base < segLOWEST` 是硬约束（§2.4）。
6. **ADT 回填**：`AdtNode()` 增加 `AuxKC`、`AuxKC-mach_header` 两个槽位（与 `RAMDisk`/`TrustCache`
   同一模式：找属性 → 记树内偏移 → 写 `{paddr, length}`），并在 `devicetree.py:386-390` 的 `mappings`
   里加 `('AuxKC', bytes(16))`、`('AuxKC-mach_header', bytes(16))`（带 kext 时才生成）。
7. **失败即回退**：任何一步失败都走现有 `Fail:` 路径（`boot refused: %r; firmware retained`），
   不进入内核——保持现有“拒绝就留在固件”的行为。

L1 的净效果：**即使 L2/L3 都还没做，loader 也会把 rev2 的 kext 接收、校验、日志跑通**，
这对阶段 1 的“日志出现 loader 接收”验收是独立可测的。

### 4.3 L2：`KextPrelink`（编译期链接，新工具）

位置：`UniXNU/kits/XnuPrelink/kext_prelink.py`（复用 `kc_image.py`、`native_prelink.py`、
`emit_prelink.py` 的 Mach-O/符号表/指针表代码）。

输入：`kernel.macho`（native prelink 产物）、`kext bundle`（plist + executable）、
可选 `roots`（已选组件，用于解析 kext 对它们的 import）。

输出：`kernel.macho.kextkc`（独立 Mach-O collection）+ `kext_prelink.json` 报告。

必须满足的不变量（工具里逐条断言，构建期失败优于开机失败）：

1. executable 是 thin AArch64 `MH_KEXT_BUNDLE`（filetype 11，subtype 0/2）。
2. `__PRELINK_INFO,__info` 含 `_PrelinkInfoDictionary`（每个 kext 一个 dict，含 `CFBundleIdentifier`、
   `OSBundleLibraries`、`_PrelinkExecutableLoadAddr/Size`、`_PrelinkKmodInfo`、可选 `_PrelinkExecutableSourceAddr`）、
   KC 自己的 `_PrelinkKCID`，以及 `_BootKCID`（构建期先填本内核的 `_PrelinkKCID`，loader 可覆盖）。
   kext 代码/数据段必须使用内核认的段名（`kPrelinkTextSegment` = `__PRELINK_TEXT`、
   `__PLK_TEXT_EXEC`、`__PLK_DATA_CONST`、`__PRELINK_DATA`），因为
   `addKextsFromKextCollection()` 按 `text_seg_name` 找代码（`OSKext.cpp:10688-10740`）。
3. 所有未定义符号都能在 (native kernel exports ∪ 已选组件 exports) 里唯一解析；
   未解析符号按名列出并失败（不要静默留下 0）。
4. 所有重定位/指针站点被处理：arm64 `ARM64_RELOC_*`（branch26/page21/pageoff12/pointer/subtractor
   /addend）、`_PrelinkLinkKASLROffsets` 指针表覆盖每个绝对指针；slide 与内核一致。
5. `__DATA,__kmod_info` 字段改写一致（`address`、`start`、`stop` 与 `_PrelinkExecutableLoadAddr` 对齐），
   与 `emit_prelink.py:250-262` 现有的 kmod 改写逻辑同源。
6. KC 的段布局满足 `arm_vm_auxkc_init()` 的断言（RW 段在前、RO 段结束于 `segHIGHESTROAuxKC`）。
7. receipt section（`kReceiptInfoSegment`/`kAuxKCReceiptSection`）：若内核未定义 `VM_MAPPED_KEXTS`
   就必须有；最小实现 = 每个 kext 一条 {identifier, cdhash}，也可用 `kona-kext` 门控临时跳过（见 L3）。

阶段 1 只要求不变量 1/2/5/6 + 一个**无外部符号**的 kext（不需要 3/4 的完整实现）。

### 4.4 L3：内核接受（补丁清单）

全部放在项目现有的 `patches/xnu/series`（新文件 `zzz-kext-inject.patch`，由 boot-arg
`kona-kext=1` 门控，默认关闭；不碰显示/输入/存储代码）。

| # | 文件/函数 | 改动 | 失败码/日志 |
| --- | --- | --- | --- |
| 1 | `libsa/bootstrap.cpp` `KLDBootstrap::readStartupExtensions()` | AuxKC 分支：当 `kona-kext=1` 时不走 `registerDeferredKextCollection` 的延迟，直接 `consume` 已解析的 plist 并调用 `OSKext::addKextsFromKextCollection(akc_mh, infoDict, kPrelinkTextSegment, uuid, KCKindAuxiliary)`；之后 `start_matching` | 成功：`kona kext: auxkc accepted: %u kexts`；失败打印返回码 |
| 2 | 同上（AuxKC 分支入口） | 打印阶段标记：`kona kext: auxkc hdr=%p payload=%p (DT ranges)` / `uuid match` / `missing receipt` | 便于“成功/失败都记录阶段与错误码” |
| 3 | `libkern/c++/OSKext.cpp`（`#if !defined(VM_MAPPED_KEXTS)` receipt 检查，约 13085-13095） | 门控：`kona-kext=1` 时把 “missing receipt” 降级为 warning（阶段 1 免做 receipt；正式版补 KC receipt） | 警告带 collection id |
| 4 | （可选，仅当 L1 无法填 `_BootKCID`）`OSKext::validateKCFileSetUUID` | 门控放宽 uuid 比较，打印两端 uuid | 默认不打 |

明确**不需要**的内核改动：不需要内核链接器、不需要改 `OSKext` 的 prelink 解析、不需要动
`kext_alloc`/`VM_MAPPED_KEXTS`、不需要动显示/输入/存储补丁；`arm_vm_init.c` 的 AuxKC 映射与
`arm_vm_auxkc_init()` 原样复用。

### 4.5 协议语义如何自洽

rev2 的 `UNIXNU_LOADER_KEXT` 是“未修改的 bundle 文件”，而 XNU 只能消费已链接镜像。
本设计的对齐方式是**两段式**：

- `Kexts/KextCount` 承担“传入 + loader 校验 + boot policy 判定”；
- `kernel.macho.kextkc` 承担“已链接、可执行”的载体（编译期由 vendor 工具产出，等价于 macOS 的
  aux KC 由 kmount 预链接）；
- loader 用 bundle 的 identifier/代码哈希去**核对** KC 条目，确保“payload 里 staged 的 kext”
  与“实际注入的代码”是同一个东西。这是本设计对契约的唯一解释性扩展，阶段 1 会在日志里显式打印
  两侧的 identifier + 哈希，便于复核。

如果后续要求“bundle 原样、loader 现场链接”（方案 A），只需替换 L2（loader 内 kxld），L1/L3 不变。

### 4.6 安全 / AMFI

- 默认 `kona-kext=0`：AuxKC 不映射、不注册，与现状等价。
- `kona-kext=1` 是我们自己的开发镜像开关（和现有 `kona-*` 诊断开关同一层级），不影响正式 boot-args。
- AMFI：内存 AuxKC 的 kext 走 `addKextsFromKextCollection`，在 macOS 上由 AMFI 的 boot policy 保证；
  我们这份内核的 AMFI 已有项目补丁（`UNIXNU_DIAGNOSTIC_AMFI` + `amfi-only-platform-code` 等 ADT 值）。
  阶段 1 若在 `addKextsFromKextCollection` 处被 AMFI 拒绝，错误码会出现在补丁 #1 的日志里，
  再决定是补 KC 签名路径还是用现有诊断开关——**这是阶段 1 的主要不确定项，见 §7**。

---

## 5. 阶段 1 计划（确认后执行）

目标：一个本地构建的 `boot-ufs127.img`，日志能区分“loader 接收 + 校验”和“XNU 加载尝试”两个阶段，
成功/失败都带错误码。**不刷机**（按约束）。

### 5.1 拆成 3 个可独立验证的里程碑

| 里程碑 | 内容 | 观测点 | 不需要的东西 |
| --- | --- | --- | --- |
| 1a | L1 全量 + L3 #1/#2/#3；KC 里只放 **codeless kext**（`org.in2020.TestKext`，只有 Info.plist + personality，`IOClass` 指向一个不存在的 provider 类） | loader：`kext[0] … staged`；内核：`auxkc accepted: 1 kexts` 或明确失败码；kext 注册日志 | 链接器、execute 代码、receipt 正式版 |
| 1b | KC 增加一个**自包含**最小 `MH_KEXT_BUNDLE`（`__TEXT` 全是 PC 相对指令，`__DATA,__kmod_info` 的 start 指向本 kext 内 `ret` 函数；无未定义符号 → 无需符号解析） | `OSKext` 调 start，打印我们的 `kona-test-kext: start=%d`；kmod 注册 | 符号解析/重定位（只需 pointer 表 + slide 的最小实现） |
| 1c | L2 的符号解析/重定位接上（`KextPrelink`），换用引用一个真实内核符号（如 `IOLog`/`kprintf`）的测试 kext | 未定义符号表为空、`kext_prelink.json` 里 bindings 全 resolved | IOGraphicsFamily 本身 |

1a 就能满足“日志出现 loader 接收 + XNU 加载尝试”的字面验收；1b 证明代码真的被装进内核并执行；
1c 才需要完整链接器。

### 5.2 构建与产物

沿用现有模式（共享锁 + `JOBS=6`）：

```sh
cd /opt/UniXNU
export UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1
exec 9>/opt/in2020/build.lock; flock -w 7200 9 || exit 75
./unixnu build kernel  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --config …/configs/<cfg>.toml --out /opt/in2020/out-ufs52y -j 6
./unixnu build payload -D … --trust-cache /opt/in2020/boot/ufs50-trustcache.v2 --uefi /opt/in2020/uefi-instantnoodlep --kernel-arg kona-kext=1 …
python3 ./unixnu bootimg -D … --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd --dtb /opt/in2020/data/partitions/fdt.dtb -o /opt/in2020/boot/boot-ufs127.img
```

产物与四个 md5（沿用 item 14 的 `make_docs_126.py` 口径）：

1. `/opt/in2020/boot/boot-ufs127.img`
2. `out-ufs52y/.../kernel/kernel.macho`
3. `out-ufs52y/.../payload/payload.img`
4. `/opt/in2020/boot/ufs50-trustcache.v2`

另加 `kext_prelink.json`、`.build-*.log`，报告写 `docs/boot-ufs127.md`。

### 5.3 验收日志锚点（成功/失败都要能区分）

| 阶段 | 成功锚点 | 失败锚点 |
| --- | --- | --- |
| loader 接收 | `DARWINBOOT: kext[0] …: bundle=Kexts/In2020TestKext.kext plist=… exec=…` | `kext <id>: invalid AArch64 MH_KEXT_BUNDLE` / `empty plist` / `not covered by prelinked collection` |
| loader 放置 | `kext injection ok (1 kexts, kc=…, auxkc pa=0x…)` | `used > window` / `auxkc pa above kernel base` / ADT 槽位缺失 → `EFI_COMPROMISED_DATA` |
| 内核映射 | `kona kext: auxkc hdr=… payload=…` | `auxkc_base not below segLOWEST`（panic 前的 assert） |
| 内核校验 | `uuid match` / `auxkc accepted: N kexts` | `Early boot AuxKC doesn't appear to be linked against the loaded BootKC` / `missing receipt` / AMFI 拒绝码 |
| kext 启动 | `kona-test-kext: start=…` | `OSKext … load failed: 0x…` |

### 5.4 回滚

- loader/内核改动都在独立 patch/分支里，`kona-kext=0` 时行为与 ufs126 逐字节等价（AuxKC 槽位不生成、
  KC 不读、补丁不进入分支）。
- 构建失败或镜像不可用则丢弃 `out-ufs52y` 的新 kernel/payload，不改 UFS 主线补丁与显示/输入代码。

---

## 6. 阶段 2 计划（IOGraphicsFamily）

1. **提取**：从 `Cryptex1,SystemOS`（`/opt/UniXNU/out/ipsw/20F66/096-04666-078.dmg`，sha256 见 §1.5）
   解出 `/System/Library/Extensions/IOGraphicsFamily.kext`（APFS/HFS dmg，用现有 ipsw 工具链/7z 路线；
   具体路径解出后核对）。
2. **核对**：`CFBundleIdentifier`、`OSBundleLibraries`（依赖闭包必须在 native kernel exports ∪
   roots 组件里闭包）、`CFBundleExecutable` 的 arch/subtype（thin arm64/arm64e）、`__kmod_info`、
   `IOKitPersonalities`（`IOProviderClass` 是否指向 `IOFramebuffer`/`IOMobileFramebufferLegacy`）。
3. **可加载性判定**（三选一，按 §3 顺序尝试）：
   - B：`KextPrelink` 预链接 → AuxKC → 链路加载；
   - C：找一份含 IOGraphicsFamily 的 20F66 kernelcache，用现有 rebind 逻辑搬段（快，但 ABI 需核对）；
   - D：IOGraphics 源码内置。
   任一路线产出 `iodisplay` 可用的内核镜像后，执行现有 `attachDisplayObject()`，观测
   `IODisplay` 是否出现、backboardd 是否 `open AppleH1CLCD`（显示线 A 的判据，沿用 ufs122 代码，
   不改显示/输入逻辑）。
4. 每个镜像给四个 md5，报告 `docs/boot-ufs12x.md`；不刷机，上机由你决定。

---

## 7. 风险与需要确认的决策点

1. **链接边界**：是否接受“stage 的是 bundle、注入的是编译期预链接 KC”这个两段式（§4.5）？
   若要求“bundle 原样、loader 现场链接”（方案 A），阶段 1 的工期从 ~1 周变 ~1 个月量级。
2. **内核补丁许可**：`zzz-kext-inject.patch` 需要改 `libsa/bootstrap.cpp` + receipt 门控。
   这是启动路径上的第一个补丁，是否允许（仍在 `kona-kext=1` 门控下）？
3. **AMFI**：内存 AuxKC 的 kext 是否需要先做一份带 receipt/签名的 KC；还是允许阶段 1 用
   `kona-kext=1` + 现有 AMFI 诊断开关先看错误码？这决定 1a 能否一次通过。
4. **IOGraphicsFamily 路线**：是否同意 §6 按 B→C→D 顺序尝试；若你更想要“最短路径看到 IODisplay”，
   可以直接从 C/D 起（C 需要我再找/下载一份带该 kext 的 kernelcache）。
5. **`auxkc_base < segLOWEST`**：若我们的窗口布局无法在 kernel 段下方找到满足断言的物理 run，
   需要放宽 `arm_vm_init.c` 的断言（内核改动 #5，风险更高）。阶段 1 先按严格约束做，
   实测失败再回来讨论。

---

## 8. 参考（源码清单）

| 主题 | 位置 |
| --- | --- |
| 协议定义 | `UniXNU/package/UniXNUPkg/Include/Protocol/UniXNULoader.h:19-52` |
| 生产端调用 | `UniXNU/package/UniXNUPkg/Library/UniXNULib/Boot.c:53-92` |
| bundle 校验/staging | `UniXNU/package/UniXNUPkg/Library/UniXNULib/Kext.c:12-207` |
| kext 配置 | `UniXNU/package/UniXNUPkg/Library/UniXNULib/Config.c:654,1003,1201`；`package/Scripts/kext-fixtures.py` |
| 上游 loader 拒绝 | `refs/DarwinBoot/DarwinBootPkg/Driver/DarwinBoot.c:1010-1014`（1483 行，HEAD `59fcf5d`） |
| 我们的 loader 拒绝/协议 | `UniXNU/drivers/DarwinBoot/DarwinBootPkg/Driver/DarwinBoot.c:518-521,738`（768 行，sheng 变体） |
| ADT 槽位模式 | 同上 `:197-286`（`AdtNode`）、`:233-242`（RAMDisk/TrustCache）；生成端 `UniXNU/scripts/unixnu/devicetree.py:386-390` |
| 固件集成 | `uefi-instantnoodlep/Platforms/OnePlus/instantnoodlepPkg/instantnoodlep.dsc:102`；`board.toml` `loader="firmware"` |
| prelink 现状 | `UniXNU/kits/XnuPrelink/emit_prelink.py:117-262`、`native_prelink.py:122-266`（按符号名 rebind）、`kc_image.py`、`fileset_emit.py` |
| 内核无链接器 | `out-ufs52y/feeds/xnu-f4caed5c/libkern/kxld/Makefile:1-5` |
| AuxKC 映射 | `…/osfmk/arm64/arm_vm_init.c:1285-1366,1183-1215,2187` |
| AuxKC 校验/加载 | `…/libsa/bootstrap.cpp:195-215,250-307`；`…/libkern/c++/OSKext.cpp:13050-13115,13995-14015,13598-13600` |
| prelink 元数据键 | `…/libkern/libkern/prelink.h:38-63` |
| 历史观测 | `docs/display-handover.md`（ufs122：IOGraphicsFamily 无法预链接 / 运行期加载被禁） |
