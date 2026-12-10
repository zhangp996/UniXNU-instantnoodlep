# PMGR nub 路线（XNU_SHENG_PMGR）——AMFI 规格、最小 nub 与去补丁构建

## 0. 结论先行

AMFI 的 `ConfigurationSettings` 初始化只做一件事：拿 `IOService::serviceMatching("ApplePMGRNub")`
的匹配字典，`waitForMatchingService` 30 秒，再 `safeMetaCast` 到 `ApplePMGRNub::gMetaClass`。
拿不到就调用 `0x494e640` 的 fatal helper，panic 文本为
`"AMFI: No PMGR?\n" @ConfigurationSettings.cpp:152`。拿到之后只对 `nub+0x88` 的 provider
做一次 32 位 AON 读、`|=4`、再写回，并打印 `AMFI: PMGRAON latched to: %x`。

因此**路线可行**：不需要实现电源域，只要在 AMFI 初始化之前把**真正的 ApplePMGRNub 实例**
注册进 IORegistry；provider 可以是 NULL（`readAon` 返回 `0xffffffff`，`writeAon` 空操作）。
原先 0x4935914 的 AMFI 二进制补丁可以完全删除。

## 1. AMFI 反汇编规格

分析对象：`out/ipsw/20F66/kernelcache.decompressed`（原始 kernelcache，sha256
`e6fa7559…`）与 `out/instantnoodlep/ios-16.5-20F66/.../kernel.macho`（已含 AMFI 补丁的
prelink 结果）。原始 kernelcache 中对应未打补丁的站点是 `0xfffffff00570190c`，其后继
指令为 `0x9400634b`（`bl 0x571a640`），与 10-27 的 `0x9400634B` 一致。

### 1.1 判定函数：`ConfigurationSettings` init，built VA `0xfffffff004935730`

```
0x4935730  sub sp, sp, #0x50; ...            ; 函数入口
0x4935744  adrp x8, 0x5eea000; ldrb w8,[x8,#0x1ad]; cbnz -> 0x49357d8  ; 已初始化则跳过
0x4935750  adrp x0, 0x4061000; add x0,#0xc0a ; x0 = "ApplePMGRNub"
0x4935758  mov x1, #0
0x493575c  bl  0x494ef6c                     ; IOService::serviceMatching("ApplePMGRNub")
0x4935764  mov x1,#0xac00; movk x1,#0xfc23,lsl16; movk x1,#6,lsl32
0x4935770  bl  0x494ef78                     ; IOService::waitForMatchingService(dict, 30s)
0x4935774  mov x21, x0                       ; 保存 wait 结果
0x4935778  adrp x8, 0x5ee9000; ldr x8,[x8,#0xc8]  ; x8 = &ApplePMGRNub::metaClass
0x4935780  ldr x1, [x8]                      ; x1 = ApplePMGRNub::gMetaClass = 0x6c3b780
0x4935784  bl  0x494ee7c                     ; OSMetaClassBase::safeMetaCast(wait_result, meta)
0x4935788  cbz x0, 0x493590c                 ; cast 失败 -> "No PMGR?" 冷块
...
0x4935790  bl  0x494ee10                     ; AMFI read  (GOT 0x5ee90b8)
0x4935794  orr w21, w0, #4
0x4935798  mov x0, x20                      ; nub
0x493579c  mov x1, x21
0x49357a0  bl  0x494ee1c                     ; AMFI write (GOT 0x5ee90c0)
0x49357a4  str x21, [sp]
0x49357a8  adrp x0, 0x4061000; add x0,#0xc17 ; "AMFI: PMGRAON latched to: %x\n"
0x49357b0  bl  0x494ecf0                     ; printf
0x49357b4  ldr x8,[x20]; ldr x8,[x8,#0x28]  ; nub->release()
0x49357b8  br  x8
```

失败冷块（`0x493590c`）：

```
0x493590c  mov x0, x21
0x4935910  mov x1, x21
0x4935914  bl  0x494e640      ; 原始 0x9400634b，被补丁改成 b 0x493586c (0x17ffffd6)
0x4935918  ; 下一个函数入口（调用者的返回地址正是这里）
```

fatal helper（`0x494e640`）：

```
0x494e640  cbz x0, 0x494e660
0x494e650  ldr x8,[x0]; ldr x8,[x8,#0x28]; mov x0,x1; blr x8   ; release
0x494e660  adrp x8,0x4061000; add x8,#0x9c4   ; x8 = "ConfigurationSettings.cpp"
0x494e668  mov w9,#0x98                       ; line 152
0x494e66c  stp x8,x9,[sp]
0x494e670  adrp x0,0x4061000; add x0,#0xc35   ; x0 = "\"AMFI: No PMGR?\\n\" @%s:%d"
0x494e678  bl  0x494f548                      ; panic
```

字符串证据（built image，`__PRELINK_TEXT`）：

| VA | 内容 |
|---|---|
| `0x4061c0a` | `ApplePMGRNub` |
| `0x4061c17` | `AMFI: PMGRAON latched to: %x\n` |
| `0x4061c35` | `"AMFI: No PMGR?\n" @%s:%d` |
| `0x40619c4` | `ConfigurationSettings.cpp` |
| `0x406191b` | `AMFI: finished: %i %i\n` |

### 1.2 失败条件

1. `IOService::serviceMatching("ApplePMGRNub")` 返回空/匹配不到；
2. `waitForMatchingService(dict, 30s)` 超时或返回空；
3. `safeMetaCast(wait_result, ApplePMGRNub::gMetaClass)` 返回空（服务不是 ApplePMGRNub 或其子类）。

三者任一成立即走 `0x4935914 -> 0x494e640 -> 0x494e678 -> panic`。没有其它判定。

### 1.3 AMFI 对 provider 的消费方式

`0x494ee10`/`0x494ee1c` 是 AMFI 的 import thunk：

```
0x494ee10  adrp x16,0x5ee9000; ldr x16,[x16,#0xb8]; br x16  ; -> 0x48c183c
0x494ee1c  adrp x16,0x5ee9000; ldr x16,[x16,#0xc0]; br x16  ; -> 0x48bfec4
```

`ApplePMGRNub::readAon`（`0x48c183c`，ApplePMGR kext `__TEXT_EXEC`）：

```
0x48c183c  ldr x0,[x0,#0x88]      ; provider
0x48c1840  cbz x0, 0x48c1850
0x48c1844  ldr x8,[x0]            ; provider vtable
0x48c1848  ldr x1,[x8,#0x9b8]     ; slot 311
0x48c184c  br  x1
0x48c1850  mov w0,#-1; ret        ; provider == NULL -> 0xffffffff
```

`ApplePMGRNub::writeAon`（`0x48bfec4`）：

```
0x48bfec4  ldr x0,[x0,#0x88]
0x48bfec8  cbz x0, 0x48bfed8
0x48bfecc  ldr x8,[x0]; ldr x2,[x8,#0x9c0]; br x2   ; slot 312
0x48bfed8  ret
```

结论：**provider==NULL 完全满足 AMFI**。若 provider 非空，vtable 偏移是 `0x9b8`/`0x9c0`
（本 16.5 kernel 的 slot 311/312；注意不是 sheng 参考内核的 0xa00/0xa08/slot 320/321）。

### 1.4 关键启动时前提：metaclass 是 __PRELINK_DATA 里的 0

在本镜像里：

- `ApplePMGRNub::metaClass` 变量在 `0x5ed8fd8`，其值 `0x6c3b780`；
- `ApplePMGR::metaClass` 变量在 `0x5ed3ad8`，其值 `0x6c3b410`；
- 但 `0x6c3b780` 与 `0x6c3b410` 两个 `OSMetaClass` 对象在镜像文件里**全 0**，
  它们位于 `__PRELINK_DATA`，要等 `com.apple.driver.ApplePMGR` 的静态初始化
  （`gMetaClass` 构造）在启动时跑过才有效。

所以 `_sheng_pmgr_run` 必须先 `OSKextLoadKextWithIdentifier("com.apple.driver.ApplePMGR")`，
再按名字查 `ApplePMGRNub` 并检查 `getClassSize()` 非 0，否则不要 `alloc()`。
这正是本轮实现里最关键的运行时顺序。

## 2. 最小 nub 实现

文件：`/opt/in2020/pmgr-device/drivers/PMGRNub/PMGRNub.cpp`（独立 worktree `pmgr-device`）
构建脚本：`/opt/in2020/pmgr-core/scripts/build-pmgr-nub.py`
归档：`build/sheng-platform-power/libShengPlatformPower.a`
调用点：device patch `patches/xnu/sheng-pmgr-hook.patch` 在 `bsd_init()` 的
`bsd_bufferinit()` 之后调用 `sheng_pmgr_run()`（与 `patches/xnu/sheng-platform-power.patch`
同一位置；8796 系列的 bsd_init.c 行号不同，已用实际 8796 源生成 hunk）。

实现要点（不硬编码任何 kext 地址、vtable 或对象大小）：

1. 仅当 `PE_parse_boot_argn("pmgr") == 2` 时运行。
2. `OSKextLoadKextWithIdentifier("com.apple.driver.ApplePMGR")` 触发 prelinked kext 的静态初始化。
3. `OSMetaClass::getMetaClassWithName(OSSymbol::withCString("ApplePMGRNub"))`，
   校验 `getClassSize()` 在 `0x100..0x4000`（防止对未构造的 __PRELINK_DATA 解引用）。
4. `nubMeta->alloc()` 得到真正的 `ApplePMGRNub` 实例（metaclass 正确，AMFI 的
   `safeMetaCast` 天然通过）。
5. `nub->IOService::init(platform)`（限定调用绕过 ApplePMGRNub 自己的 init），
   `nub->setName("sheng-pmgr-nub")`，把 `+0x88` 显式置 0。
6. `nub->IOService::attach(platform)` + `nub->IOService::registerService(kIOServiceSynchronous)`
   使服务进入 IORegistry，可被 `serviceMatching`/`waitForMatchingService` 找到。
7. `IOLog` 输出：kext load 返回值、metaclass/classSize、nub 指针和 "provider 0, read 0xffffffff"。

## 3. 开关与去补丁

- device `configs/instantnoodlep_defconfig`: 增加 `CONFIG_XNU_SHENG_PMGR=y`。
- core profile `profiles/os/ios-16.5-20F66/profile.toml`:
  `["kernel"."prelink"] "patches"` 从 `["scripts/patch-amfi-skip-init.py"]` 改为 `[]`。
  0x4935914 不再被改；`scripts/unixnu/kernel.py` 本身没有该地址，只是执行 profile patches 列表。
- device `board.toml` `[kernel].archives`: 增加 `"build-pmgr-nub.py"`。
- `build-xnu-4k-baseline.sh` 已有 `XNU_SHENG_PMGR` 消费点（bsd_init.o CFLAGS、
  `-Wl,-force_load,$ROOT/build/sheng-platform-power/libShengPlatformPower.a`），无需新增五步。

## 4. 验证点

串口应有：

1. `sheng-pmgr: com.apple.driver.ApplePMGR load -> 0`
2. `sheng-pmgr: ApplePMGRNub meta … classSize 0x740`
3. `sheng-pmgr: published ApplePMGRNub nub … (provider 0, read 0xffffffff)`
4. `AMFI: PMGRAON latched to: ffffffff`
5. `AMFI: finished: 1 0`

不应出现：`AMFI: No PMGR?`、`AMFI: finished: 1 1` 之后的新 panic、`bsd_init` 回退。

## 5. 下一轮若失败，先改哪一处

- **`sheng-pmgr: ApplePMGRNub metaclass not registered` 或 `class not initialized`**：
  `OSKextLoadKextWithIdentifier` 没有让 prelinked ApplePMGR 的静态初始化跑起来。
  下一轮改为 `OSKext *k = OSKext::lookupKextWithIdentifier(...); k->start();`，
  或在 `_sheng_pmgr_run` 里对 ApplePMGR 的 kmod 手动 `OSMetaClass::preModLoad/postModLoad`
  （sheng 参考里对自己的 kmod 就是这么做）。
- **nub 发布日志出现，但 AMFI 仍 `No PMGR?`**：说明 `waitForMatchingService` 没匹配到。
  下一轮改用原 `ApplePMGRNub::init(from, provider)` helper 创建并 `start()` nub，
  或把 nub 直接 attach 到 `IORegistryRoot`/platform 并 `registerService()` 后
  `waitForMatchingService` 回读确认；检查 `IOClass` 属性是否为 `ApplePMGRNub`。
- **panic 在 `ldrb w8,[provider,#0xe4]` 或 provider 相关地址**：说明走了 provider 非空路径。
  下一轮要么确保 `+0x88` 在注册前为 0，要么实现 `ShengPlatformPower` ABI provider
  （本轮已避免该路径）。
- **`sheng_pmgr_run` 未被调用**：确认 device patch 在 8796 系列里应用到了 `bsd_init.c`
  的 `bsd_bufferinit()` 之后，且 `bsd_init.o` 的 CFLAGS 里有 `-DXNU_SHENG_PMGR=1`。
- **调用时机太晚**：若 AMFI 的 `ConfigurationSettings` 在 bsd_init 之前已跑，
  把 hook 前移到 `early_security_init` 或 `IOKitInitialize` 之前，并重新评估
  ApplePMGR 静态初始化的可用性。

## 6. 构建产物与静态验证（2026-12-10，clean branch build）

独立环境（未触碰 `/opt/UniXNU` 与设备仓 main 工作树）：

- core worktree：`/opt/in2020/pmgr-core`，分支 `pmgr-nub`，实现 commit `39aa9e8`
- device worktree：`/opt/in2020/pmgr-device`，分支 `pmgr-nub`，实现 commit `516050c`
- 独立输出：`/opt/in2020/pmgr-out/instantnoodlep/ios-16.5-20F66/`
- 远端推送：本机 WSL 没有 GitHub 凭据（`git push` 报 could not read Username），
  所以**没有推远端、没有开 PR**；已附 patch series 与 git bundle 供推送。

### 6.1 新内核（由本分支源码重编译）

| 项 | 值 |
|---|---|
| 文件 | `kernel/kernel.macho` |
| 大小 | 55,824,384 B |
| md5 | `1a66c09f60fed50f5154295c7e5326e9` |
| sha256 | `9ef6fb9456a5c80bd6c0d52d8971aa38473bc3c47a1ab578aa88282fda393f1b` |
| `_sheng_pmgr_run` | `0xfffffff0079b6b30`，类型 `S`（强符号） |
| `_bsd_init` | `0xfffffff0076bcc80` |
| 调用点 | `0xfffffff0076bd134: 7fe60b94 bl #0xfffffff0079b6b30` |
| `bsd_init.o` | `U _sheng_pmgr_run`；compile 记录 `source = .../pmgr-out/.../tree/.cache/xnu-work/bsd/kern/bsd_init.c`、`XNU_SHENG_PMGR=1` |
| `AMFI: No PMGR` 串 | 1 条，file offset 18103350 |
| `AMFI: finished` 串 | 1 条，file offset 18102555 |

**AMFI 补丁已去除**：`VA 0xfffffff004935914` 的指令字是 `0x9400634b`
（`bl 0xfffffff00494e640`，原始 fatal helper 调用），不是补丁后的
`0x17ffffd6`（`b 0x493586c`）。profile 的 `["kernel"."prelink"] "patches"`
已为 `[]`，`scripts/patch-amfi-skip-init.py` 不再被调用。

### 6.2 boot-pmgr1.img

payload FAT 只替换了 `::/EFI/UniXNU/Payloads/kernel.macho`；从镜像回读的
kernel md5 与新内核一致。`kernel.macho.adt`、`kernel.macho.trustcache`、
Data seed（`scratch-data.img`）与 ADT/CS/UFS 均保持原样。

| 项 | 值 |
|---|---|
| 文件 | `/opt/in2020/boot/boot-pmgr1.img` |
| 大小 | 139,321,344 B |
| md5 | `d438566646bd8dfeb2c122766201fb93` |
| sha256 | `d6d2c584cc349d7b1964d7bd7564ce5433e693276e2d2ae5f14df90c23d75149` |
| payload.img | md5 `6f5e7e7122168fe20f389fff2ee11ce1`，128 MiB |
| payload 内 kernel | md5 `1a66c09f60fed50f5154295c7e5326e9` |

### 6.3 改动文件

core（`39aa9e8`）：

- `profiles/os/ios-16.5-20F66/profile.toml`：`patches = []`
- `scripts/build-pmgr-nub.py`：新增 archive builder
- `PMGR-REPORT.md`：本报告

device（`516050c`）：

- `configs/instantnoodlep_defconfig`：`CONFIG_XNU_SHENG_PMGR=y`
- `board.toml`：`[kernel].archives += "build-pmgr-nub.py"`
- `patches/xnu/sheng-pmgr-hook.patch`：`bsd_bufferinit()` 后调用 `sheng_pmgr_run()`
- `patches/xnu/series`：追加该 patch
- `drivers/PMGRNub/PMGRNub.cpp`：最小 ApplePMGRNub 发布器
- `PMGR-REPORT.md`：本报告

`build-xnu-4k-baseline.sh` 原本就消费 `XNU_SHENG_PMGR`（bsd_init.o CFLAGS 和
`-Wl,-force_load,.../libShengPlatformPower.a`），本轮未改。

### 6.4 构建过程中发现并修正的问题

第一次构建复用了从 main 输出树复制来的 `build/xnu/ios-obj` 对象目录；这些
子目录里的生成 Makefile 第 1 行仍是 `SOURCE_DIR=/opt/UniXNU/out/...`，`make`
因此从 **main 的 xnu-work** 编译 `bsd_init.c`，`bsd_init.o` 里没有
`_sheng_pmgr_run`（只有 archive 的强符号被 force-load，没有调用点）。
删除 `build/xnu/ios-obj`、`ios-sym`、`ios-dst` 后，`unixnu build kernel`
重新生成对象目录（`SOURCE_DIR` 指向本分支树）并干净重编译；最终取证见
`PMGR-EVIDENCE.md` 的 B/C 段：`bsd_init.o` 有 `U _sheng_pmgr_run`，
`_bsd_init` 在 `0x76bd134` 真的 `bl` 到 `0x79b6b30`。

### 6.5 限制

- 按任务要求**没有上机**；串口验证点（无 `No PMGR?`、`PMGRAON latched`、
  `AMFI: finished: 1 0`）尚未实机采集。
- provider 是 NULL 的最小 nub（AMFI 读 0xffffffff、写空操作），不是
  ApplePMGR/IOPMGR 的真实电源 ABI；`security_bypass=true` 保持不变。
- 未改记录侧（`docs/security-bringup.md` 等属记录分支）。
- `OSKextLoadKextWithIdentifier` 能否在 bsd_init 时机让 prelinked ApplePMGR
  的静态初始化就位，仍需实机日志确认；代码在 classSize=0 时会打印
  `ApplePMGRNub class not initialized` 并返回。

## 7. 复现须知（构建陷阱）

**不要把别的输出树的 `build/xnu/ios-obj` 直接复制过来用。** 该目录里每个子目录的
生成 `Makefile` 第 1 行是绝对路径：

```
SOURCE_DIR=/opt/UniXNU/out/instantnoodlep/.../tree/.cache/xnu-work
```

`make -C .cache/xnu-work` 会按这个 `SOURCE_DIR` 去编译，而不是当前树的
`.cache/xnu-work`。结果就是：对象看起来都重编了，但 `bsd_init.c` 来自 main 的
xnu-work，`bsd_init.o` 里没有 `sheng_pmgr_run` 调用，只有 archive 的强符号被
`-Wl,-force_load` 拉进来——镜像能链接，但 hook 不会执行。

正确做法：

1. 复制 20F66 组装树做增量构建时，**删除**：
   `build/xnu/ios-obj`、`build/xnu/ios-sym`、`build/xnu/ios-dst`
   （`scripts/build-xnu-4k-baseline.sh` 会在 `unixnu build kernel` 的 bootstrap
   pass 里重新生成这些目录，`SOURCE_DIR` 随即指向当前树）。
2. 链接后必须验证调用点，不要只看符号存在：

```bash
K=.../kernel/kernel.macho
B=.../tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/bsd/DEVELOPMENT/bsd_init.o
llvm-nm "$B" | grep _sheng_pmgr_run          # 期望: U _sheng_pmgr_run
llvm-nm "$K" | grep -E ' _sheng_pmgr_run$| _bsd_init$'
# 期望: _sheng_pmgr_run S（强符号），_bsd_init 有 bl 到它
```

本轮的最终证据（clean branch build）：

- `_sheng_pmgr_run = 0xfffffff0079b6b30`（`S`）
- `_bsd_init = 0xfffffff0076bcc80`
- 调用点：`0xfffffff0076bd134: 7fe60b94 bl #0xfffffff0079b6b30`
- `bsd_init.o` 的 compile 记录 `source` 指向本树
  `.../pmgr-out/.../tree/.cache/xnu-work/bsd/kern/bsd_init.c`、flag 为
  `XNU_SHENG_PMGR=1`

如果只检查 `llvm-nm kernel.macho | grep _sheng_pmgr_run`，会看到 `S` 就以为
成功；必须同时检查 `bsd_init.o` 的 `U` 和 `_bsd_init` 的 `bl`，否则就是上文
的 stale Makefile 陷阱。

## 8. boot-pmgr2：OSMetaClass::serialize panic 的修复（2026-12-10）

### 8.1 失败现象与判读

boot-pmgr1 首次上机 panic：

```
panic(cpu 0 caller 0xfffffff0079d9fd8): OSMetaClass::serialize(): Obsoleted @OSMetaClass.cpp:1490
```

`0xfffffff0079d9fd8` 是 `OSMetaClass::serialize` 里 `bl panic` 的返回地址
（紧邻 `OSBoolean::free` 符号）。boot-pmgr1 的 nub 是：

```
OSMetaClass::getMetaClassWithName("ApplePMGRNub")
nubMeta->alloc()                  // 只构造，未 init
nub->IOService::init(platform, gIOServicePlane)   // 跳过 ApplePMGRNub::init
```

对象是真正的 ApplePMGRNub 类实例，但没有跑类自己的 `init`，私有字段未初始化；
`registerService`/匹配路径一旦序列化它，就会走到 `OSMetaClass::serialize()` 的
obsolete panic。修复方向：**用原类的真实 `init` 来初始化 nub**，而不是只调基类
`IOService::init`。

### 8.2 kernelcache 里本来就有 ApplePMGRNub 类

原始 kernelcache（`out/ipsw/20F66/kernelcache.decompressed`）里：

- `grep -aob 'ApplePMGRNub'`：10123194、10124400、10129447、10133651、
  10140329、10140347、10140594、10140646、10140706、10140778 等（类名/服务名）；
- 构建出的内核里 `ApplePMGRNub::metaClass` 变量在 `0x5ed8fd8`，值为
  `0x6c3b780`；`ApplePMGRNub` 的 `getClassSize()` 为 `0x740`；
- 读/写 helper：`0x48c183c`（`ldr x0,[x0,#0x88]; ... vtable+0x9b8`，provider 空
  返回 `0xffffffff`）、`0x48bfec4`（`vtable+0x9c0`，空则直接返回）；
- kext 的 factory/init：`0x48bf3dc`（withProvider，首字 `0xa9bd57f6`）和
  `0x48bf468`（真实 `ApplePMGRNub::init`，首字 `0xd10243ff`）。

所以不需要自己造类；用原类的 `init` 即可。

### 8.3 boot-pmgr2 的实现

`drivers/PMGRNub/PMGRNub.cpp` 改为：

1. 按名字查 `ApplePMGRNub` / `ApplePMGR` 的 `OSMetaClass`；缺失才调用
   `OSKextLoadKextWithIdentifier("com.apple.driver.ApplePMGR")`，并再次查。
2. 校验 `ApplePMGRNub` 的 `getClassSize()==0x740`、`ApplePMGR` 的
   `getClassSize()==0x4b8a8`（防 `__PRELINK_DATA` 里未构造的零 meta）。
3. `OSMetaClass::allocClassWithName("ApplePMGRNub")` 分配**真正的原类实例**。
4. 构造一个最小 provider：`IOMallocZero(0x1000)`，首字指向 16 项假 vtable，
   第 7 项（`getMetaClass` 的 vptr+0x38）返回真实 `ApplePMGR` meta；其余项为
   `return 0` 的 stub；provider+0xe4 置 1。
5. 直接调用原类 init：`0xfffffff0048bf468(nub, description, provider)`。
   init 里的 `safeMetaCast(provider, ApplePMGR)` 因假 provider 返回真实 meta 而
   通过；随后 init 读到 provider+0xe4 非 0，把 `nub+0x88` 清 0 并继续完成
   其余初始化。
6. `attach(platform)` + `registerService(kIOServiceSynchronous)`。
7. 每个失败路径都用 `IOLog("pmgr2: ...")` 打出原因，并写
   `sheng_pmgr_observation[16]`；地址漂移时回退到基类 init，而不是直接 panic。

为什么不用 step 3 的 `publishResource` 退路：反汇编已证明 AMFI 在
`waitForMatchingService` 之后还做 `safeMetaCast(service, ApplePMGRNub::gMetaClass)`
（失败分支 `0x493590c -> 0x494e640 -> panic`）。`publishResource` 发布的是
`IOResources` 属性，不是可匹配的 IOService，无法通过 `safeMetaCast`，所以它
不能满足路线 A；本轮没有把它作为主路径。

### 8.4 boot-pmgr2 取证

| 项 | 值 |
|---|---|
| kernel.macho | 55,824,384 B |
| kernel md5 | `16246029a853fe83bace9d105895cf1d` |
| kernel sha256 | `a2dcb7ee5598becf3b5690d950ec530aa936b54c1439cdee1c6508d9fb6db411` |
| `_sheng_pmgr_run` | `0xfffffff0079b6b44`，`S`（强） |
| `_bsd_init` | `0xfffffff0076bcc80` |
| 调用点 | `0xfffffff0076bd134: 84e60b94 bl #0xfffffff0079b6b44` |
| `pmgr2:` 串 | 8 条（enter/load/nub meta/pmgr meta/nub allocated/fake provider/published） |
| `0x4935914` | `4b630094`，word `0x9400634b`（原始 `bl 0x494e640`） |
| boot-pmgr2.img | 139,321,344 B |
| boot-pmgr2 md5 | `f693c78a42cb132a15dbfd10a3050149` |
| boot-pmgr2 sha256 | `7f242d7828e9e9e7afeb19ab7fe2eb3cd9af4e6c2a322f99e3acca162b7219ec` |
| payload.img | md5 `b99c035838d33e74d36f2969ce5be1bc` |
| payload 内 kernel | md5 `16246029a853fe83bace9d105895cf1d` |
| boot-pmgr1 对照 | 保留，md5 `d438566646bd8dfeb2c122766201fb93` |

### 8.5 预期串口日志

```
pmgr2: enter
pmgr2: class missing before load; calling OSKextLoadKextWithIdentifier
pmgr2: load result 0
pmgr2: nub meta 0x... size 0x740
pmgr2: pmgr meta 0x... size 0x4b8a8
pmgr2: nub 0x... allocated
pmgr2: fake provider 0x...
pmgr2: calling original ApplePMGRNub::init
pmgr2: original ApplePMGRNub::init ok
pmgr2: attached to platform
pmgr2: published nub 0x... (provider 0, read 0xffffffff)
AMFI: PMGRAON latched to: ffffffff
AMFI: finished: 1 0
```

若仍 panic，最后一条 `pmgr2:` 就是失败位置；`class missing before load` 之后
没有 `load result` 说明 panic 在 `OSKextLoadKextWithIdentifier` 内部，下一轮
改为显式 `OSKext::lookupKextWithIdentifier` + `start()` 或把 hook 后移。

## 9. 实机验证：AMFI 路线 A 成功 + boot-pmgr3（2026-12-10）

### 9.1 实机证据（boot-pmgr2）

设备上首次跑 boot-pmgr2（md5 `f693c78a42cb132a15dbfd10a3050149`）的串口：

```
AMFI: PMGRAON latched to: ffffffff
AMFI: Enabling developer mode since protected data is not available
AMFI: finished: 1 1
```

没有 `AMFI: No PMGR?`，且 AMFI 二进制补丁（`patch-amfi-skip-init.py` / `0x4935914 -> b 0x493586C`）
已移除——说明 **AMFI 路线 A 在实机上通过**：kernelcache 原有 `ApplePMGRNub` 类 +
真实 `ApplePMGRNub::init` + provider=NULL 的最小 nub 满足 AMFI 的
`waitForMatchingService` 与 `safeMetaCast`。

随后 panic `rootvp not authenticated after mounting @bsd_init.c:1083`，原因是
boot-pmgr2 分支基点较早，没有主线的 rootauth/mockfs/authblob/UFS bring-up；
与 AMFI 无关。

记录侧定性仍按流程：`security_bypass=true` 保持不变，等“主线 bring-up + PMGR”
的组合镜像在主线也跑通后再统一修改。

### 9.2 boot-pmgr3 = 主线 bring-up + PMGR

当前远端 `origin/main` 落后于本机主线工作树：`zzz-rootauth-bypass`、
`zzz-exec-diag`、`zzz-mount-diag`、`zzz-shared-region-diag`、`zzz-cryptex-probe`、
`zzz-systemos-mount` 这些 patch 文件和 `mockfs=n`/owner 配置来自主线
**工作树**（device `dad9d60` + 未提交的 defconfig/series/board.toml 快照；
core `ae3a69d` + 未提交的 profile 快照），不在 `origin/main` 上。因此本轮：

1. `pmgr-nub-v2` rebase 到本机 `main`：
   - core `ae3a69d`，device `dad9d60`；
2. 把主线工作树的 bring-up 快照合入分支：
   - core profile 的 root UUID/kernel 路径 + `patches = []`（去 AMFI 补丁）；
   - device `defconfig` 的 `CONFIG_XNU_SOURCE_MOCKFS=n`、`OWNER_*`、
     `CONFIG_XNU_EXTRA_CFLAGS=...-DCONFIG_UNION_MOUNTS=1` + `CONFIG_XNU_SHENG_PMGR=y`；
   - device `patches/xnu/series` 的 rootauth/exec/mount/shared-region/cryptex/systemos
     顺序 + 末尾 `sheng-pmgr-hook.patch`；
   - device `board.toml` 的 `kona-cryptex-mount/kona-allow-unverified/kona-publish-reverse`
     与 `system_volume_auth_blob` + `build-pmgr-nub.py`；
3. 用主线 out 树快照（含 main 的 `.config`、已打好 bring-up patches 的
   `tree/.cache/xnu-work`、corecrypto/storage-abi 产物）作为构建输入，删
   `build/xnu/ios-obj/ios-sym/ios-dst` 后干净 bootstrap+link，避免上一轮
   “复制 ios-obj 但 `SOURCE_DIR` 仍指 main”的陷阱；
4. 构建日志确认按序应用了 rootauth/exec/mount/shared-region/cryptex/systemos
   和 sheng-pmgr-hook。

### 9.3 boot-pmgr3 取证

| 项 | 值 |
|---|---|
| kernel.macho | 55,824,384 B |
| kernel md5 | `02a6d59e860a46d43fe7c717b21720ff` |
| kernel sha256 | `ac47439e59adb7ebebee298200c22a6b0d4b776d2c646b4824d634bcf1841399` |
| `_sheng_pmgr_run` | `0xfffffff0079b7898`，`S`（强） |
| `_bsd_init` | `0xfffffff0076bcc80` |
| 调用点 | `0xfffffff0076bd134: d9e90b94 bl #0xfffffff0079b7898` |
| `0x4935914` | `4b630094`，word `0x9400634b`（原始 `bl 0x494e640`） |
| 主线 rootauth 串 | `kona-rootauth-bypass`、`rootvp not authenticated, continuing for bring-up ...` |
| `pmgr2:` 串 | 存在 |
| boot-pmgr3.img | 139,321,344 B |
| boot-pmgr3 md5 | `878dad49d95096da8ea2e8f869d25481` |
| boot-pmgr3 sha256 | `f9469c971ceb24ef7747f68882bd5e0d0c47fd374ee74a1fb8d1f719285b6a42` |
| payload.img | md5 `39976f3fb3b3230d03c0840214d743c5` |
| payload 内 kernel | md5 `02a6d59e860a46d43fe7c717b21720ff` |
| boot-pmgr1/2 对照 | `d438566646bd8dfeb2c122766201fb93` / `f693c78a42cb132a15dbfd10a3050149` |

预期 boot-pmgr3 串口（在 boot-pmgr2 的三行之外）：

```
pmgr2: enter
pmgr2: ... load result 0
pmgr2: nub meta ... size 0x740
pmgr2: pmgr meta ... size 0x4b8a8
pmgr2: original ApplePMGRNub::init ok
pmgr2: published nub ...
AMFI: PMGRAON latched to: ffffffff
AMFI: finished: 1 1
rootvp not authenticated, continuing for bring-up (unsigned root hash, bring-up only)
```

然后应进入 APFS 挂载与 launchd 真实 Mach-O（与主线 boot-ufs 阶段一致）。
