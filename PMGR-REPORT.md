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

## 6. 构建产物与静态验证（2026-12-10）

独立环境（未触碰 `/opt/UniXNU` 与设备仓 main 工作树）：

- core worktree：`/opt/in2020/pmgr-core`，分支 `pmgr-nub`，commit `39aa9e8`
- device worktree：`/opt/in2020/pmgr-device`，分支 `pmgr-nub`，commit `516050c`
- 独立输出：`/opt/in2020/pmgr-out/instantnoodlep/ios-16.5-20F66/`
  （复制现有 20F66 组装树做增量构建；feeds/ipsw 仅软链）

### 6.1 新内核

| 项 | 值 |
|---|---|
| 文件 | `kernel/kernel.macho` |
| 大小 | 55,824,384 B |
| md5 | `bae01fb5fec22524f9fa1d7e70b0ff58` |
| sha256 | `de1f5ae660bee2852c4ccbeb1193df1321c8390cdce7ff2646a8bfbb70897b0a` |
| `_sheng_pmgr_run` | `0xfffffff0079b75b0`，类型 `S`（强符号；device 的 weak stub 被 archive 覆盖） |
| `sheng-pmgr:` 串 | 10 条（pmgr=%d / load / meta / classSize / published 等） |
| `AMFI: No PMGR` 串 | 1 条，file offset 18103350 |
| `AMFI: finished` 串 | 1 条，file offset 18102555 |

**AMFI 补丁已去除**：在 prelink 结果里
`VA 0xfffffff004935914` 的指令字是 `0x9400634b`（`bl 0xfffffff00494e640`，
即原始 fatal helper 调用），不是补丁后的 `0x17ffffd6`（`b 0x493586c`）。
profile 的 `["kernel"."prelink"] "patches"` 已为 `[]`，`scripts/patch-amfi-skip-init.py`
不再被 `scripts/unixnu/kernel.py` 调用。

### 6.2 boot-pmgr1.img

payload FAT 只替换了
`::/EFI/UniXNU/Payloads/kernel.macho`（替换后从镜像内回读 md5 与新内核一致），
`kernel.macho.adt`、`kernel.macho.trustcache`、Data seed（`scratch-data.img`）与
ADT/CS/UFS 均保持原样。UEFI FD 与 DTB 用当前工作树的
`SILICIUM_UEFI.fd` 与 `data/partitions/fdt.dtb`。

| 项 | 值 |
|---|---|
| 文件 | `/opt/in2020/boot/boot-pmgr1.img` |
| 大小 | 139,321,344 B |
| md5 | `b5a6e6fd396c25f8a67111b2a93ddc9f` |
| sha256 | `0e073b06d182b0652895cf1938c430d9b4aaca752adf1bd5c2608734128fdfb7` |
| payload | `payload/payload.img`，128 MiB，内含新 kernel.macho |

### 6.3 改动文件

core（`39aa9e8`）：

- `profiles/os/ios-16.5-20F66/profile.toml`：`patches = []`（删除 `patch-amfi-skip-init.py`）
- `scripts/build-pmgr-nub.py`：新增，从 `IOPlatformExpert.cpo.json` 编译记录构建
  `build/sheng-platform-power/libShengPlatformPower.a`

device（`516050c`）：

- `configs/instantnoodlep_defconfig`：`CONFIG_XNU_SHENG_PMGR=y`
- `board.toml`：`[kernel].archives += "build-pmgr-nub.py"`
- `patches/xnu/sheng-pmgr-hook.patch`：bsd_init `bsd_bufferinit()` 后调用 `sheng_pmgr_run()`
- `patches/xnu/series`：追加该 patch
- `drivers/PMGRNub/PMGRNub.cpp`：最小 ApplePMGRNub 发布器

`build-xnu-4k-baseline.sh` 原本就消费 `XNU_SHENG_PMGR`（bsd_init.o CFLAGS 和
`-Wl,-force_load,.../libShengPlatformPower.a`），本轮未改该脚本。

### 6.4 未做/限制

- 按任务要求**没有上机**，所以串口验证点（无 `No PMGR?`、`PMGRAON latched`、
  `AMFI: finished: 1 0`）尚未实机采集。
- 本轮没有验证 `OSKextLoadKextWithIdentifier` 在 bsd_init 时机能否让 prelinked
  ApplePMGR 的静态初始化就位；代码在 classSize 为 0 时会明确打印
  `ApplePMGRNub class not initialized` 并返回，下一轮据此定位。
- boot 镜像没有重新签名/重新生成 payload.json 里的 `kernel_sha256`；
  引导链是否校验该 JSON 需下一轮确认（现有 payload 路径不依赖它）。
