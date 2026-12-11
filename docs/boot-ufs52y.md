# boot-ufs52y：把官方 GopFramebuffer legacy 显示后端接回主线

本轮只按 unixnu.com 官方配方做本地构建，未刷机。目标是停用前几轮的
自制 `IOMobileFramebuffer/ Service/ Legacy` 类名链、KonaDisp0 和
AppleCLCD+disp0 实验，改为 **官方 `NativeLegacyDisplay.cpp` 编译器
原生编译 + force_load** 的路线，产物 `/opt/in2020/boot/boot-ufs52y.img`。

## 1. 官方配方对照

| 官方配方项 | 本树落地 | 证据 |
| --- | --- | --- |
| `CONFIG_XNU_NATIVE_LEGACY_DISPLAY=y` | `configs/instantnoodlep_defconfig` 新增该行；越界为 `XNU_NATIVE_LEGACY_DISPLAY=1` | `out-ufs52y/.../.config:96` |
| 链接 `libNativeLegacyDisplay.late.a` | 内核脚本 `build-xnu-4k-baseline.sh` 在 `NATIVE_LEGACY_DISPLAY=1` 时 `-Wl,-force_load` 该 archive | 构建日志 `kernel.log`；最终 kernel 的 OSO 记录含 archive 成员 |
| `build-gop-legacy-display.py` 以 reference kernel 为输入 | 新增 `scripts/build-gop-legacy-display.py`，输入 `build/xnu-prelink/native-owner-mobile-graphics-candidate.macho`（缺失时打印 prelink 开关并退出） | `docs/boot-ufs52y/build-report.json` |
| `GopFramebuffer` 提供 GOP backend | `[components] include` 增加 `GopFramebuffer`（catalog revision `2bb3503f…`），使用 `drivers/GopFramebuffer/NativeLegacyDisplay.cpp` 原文 | `board.toml`；编译源哈希 `59b44731…` |
| 参数 `offline-legacy-register/gop/unit-scale/pm/phase` + `artwork-display-gamut=sRGB` | payload args：`offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB` | `payload.json.kernel_args` |
| "GOP backend mapped at 0x9c000000" | 官方实现经 `PE_current_console()` 取固件 framebuffer（本树固件实际基地址以启动打印为准），不写死 0x9c000000 | `NativeLegacyDisplay.cpp` 原文 |

保留的既有 bring-up 项：`kona-skip-ignition=1`、Data packed seed
（`data.dbr`）、carrier 补丁、2820 项 trust cache、`configs/diagnostic.toml`
的 AMFI 诊断参数、`XNU_NATIVE_PAN=1`。

## 2. 候选（官方 builder 的输入）

任务要求的
`build/xnu-prelink/native-owner-mobile-graphics-candidate.macho`
在本树初始不存在。`unixnu build kernel` 的 prelink 步骤只写
`<out>/…/kernel/kernel.macho`。因此采用官方文档的两遍法：

1. 第一遍（`CONFIG_XNU_NATIVE_LEGACY_DISPLAY` 关闭）完成内核/prelink，
   得到不含显示 archive 的 reference candidate；
2. 将该 `kernel.macho` 与其 `kernel.json` 复制为
   `build/xnu-prelink/native-owner-mobile-graphics-candidate.{macho,json}`；
3. 第二遍打开配置，archive builder 以该 candidate 的原始
   `IOMobileGraphicsFamily` 槽表做绑定，随后内核 force_load。

本树 builder 在候选缺失时打印的就是上面这条链路和实际 prelink 开关
（`--kernel … --prelinked kernelcache.decompressed --slide=-0xdcc000` 以及
包含 `com.apple.iokit.IOMobileGraphicsFamily` 的 roots 列表），不会在没有
reference kernel 的情况下继续编一个“没有显示”的内核。

候选（第一遍）sha256：`b33ca96001414fde55ebd6cfb575162e6647c239f18f473f7caf5b9d4dff18b0`。

## 3. builder 做了什么

`scripts/build-gop-legacy-display.py`（本树新增，等价于设备仓里的同名
官方脚本，但按 8796 实现）：

1. 校验候选的 plan 记录与 `com.apple.iokit.IOMobileGraphicsFamily`
   `__TEXT_EXEC` 整段哈希（不是替换成 iPadOS 17 地址）；
2. 从候选的 `__PLK_DATA_CONST` 读出 338 项 vtable，校验 0x1660 对象大小、
   9 个抽象槽共享同一个 `___cxa_pure_virtual` 目标、且 338 项后紧跟 0；
3. 生成 `build/native-legacy-display/OriginalLegacyFramebufferABI.h`：
   0..167 由 `IOService` 继承，168..337 按真实 vtable 顺序声明；抽象槽为纯虚
   （`NATIVE_LEGACY_LEAVES` 正好是这 9 个），其余为 `opaqueN`；
4. 用内核自己的编译记录
   `iokit/DEVELOPMENT/IOPlatformExpert.cpo.json` 编译 **官方**
   `drivers/GopFramebuffer/NativeLegacyDisplay.cpp`，并编译板级
   `scripts/LegacyDisplayProbe.cpp`；
5. 从 `NativeLegacyDisplay.o` 的 `__ZTV19NativeLegacyDisplay` 重定位读出
   每个槽的落点：自有方法（11 个）保留，继承的
   `IOMobileFramebufferLegacy::…`（157 个）写成
   `original-bindings.S` 的 `.globl/.set`，绑定到候选里同一槽的原始地址；
   另按候选证据绑定类构造/析构/元类/vtable 四个符号（C2
   `0xfffffff004e41bc0`、D2 `0xfffffff004e41c08`、gMetaClass
   `0xfffffff006c74540`、`__ZTV` = `0xfffffff006023250`）；
6. `llvm-objcopy` 去掉 `__DATA,__mod_init_func` 并把
   `__GLOBAL__sub_I_NativeLegacyDisplay.cpp` 全局化，`ar rcs` 生成
   `libNativeLegacyDisplay.late.a`，写 `build-report.json`。

archive sha256：`84b28b9886901089add270f92ed867495f9307268ae6b602e41c3bcc001a6ddf`。
最终 kernel（`67092920…`）里能看到 `libNativeLegacyDisplay.late.a` 的
`NativeLegacyDisplay.late.o`、`LegacyDisplayProbe.o` 成员及
`kona legacy-display:` 字符串，说明 force_load 生效。

## 4. 槽位表证据与无法推导项

8796 `IOMobileFramebufferLegacy`：338 槽、对象 0x1660、vtable
`0xfffffff006023260`、抽象槽
`211,212,242,243,292,293,321,322,329`。

从 kext 反汇编 + `__PRETTY_FUNCTION__` 交叉引用可确认的原始方法
（`docs/boot-ufs52y/build-report.json:slot_names`）：

| 槽 | 原始方法（证据） |
| ---: | --- |
| 177 | `isLayerValidForSwap` / `record_swap_info_gated` |
| 178 | `swap_submit` |
| 190 | `get_HDCP_downstream_state_gated` |
| 191/192/194 | `hdcp_send_request_gated` / `hdcp_get_reply` / `get_protection_options_gated` |
| 206 | `get_color_remap_mode` |
| 241 | `disp_has_no_clients_gated` / `setSystemConsoleMode_gated` |
| 254 | `hotPlug_notify_gated` |
| 287 | `setDisplayRefreshProperties` |
| 301 | `reprogramDisplayWithDummyAPT_gated` |
| 308 | `verifyKeepOnScreen_gated` / `writeDebugInfo_gated` |
| 323 | `getCurrentActiveRegions_gated` / `isDevice` |
| 324 | `updateBufferMappingCount_gated` |
| 330 | `clear_up_swap_queue_gated` |
| 333 | `surface_complete` / `spinner_surface_alloc` |

官方 `NativeLegacyDisplay.cpp` 在 iOS 16.5 实际编译的 11 个非基类入口，
按“槽位证据优先，其次按 cpp 声明顺序”落位：

| NativeLegacyDisplay 方法 | 8796 槽 | 证据级别 |
| --- | ---: | --- |
| `validateSwap` | 177 | 证据：唯一 swap 校验方法 `isLayerValidForSwap` |
| `getRefreshAttributes` | 287 | 证据：`setDisplayRefreshProperties` |
| `kickSwapQueue` | 330 | 证据：`clear_up_swap_queue_gated` |
| `collectCompletionReports` | 333 | 证据：`surface_complete` |
| `isMainDisplay` | 334 | **无法推导**，按声明顺序 |
| `getDotPitch` | 335 | **无法推导**，按声明顺序 |
| `supportedFrameInfo` | 336 | **无法推导**，按声明顺序 |
| `startHardware` | 337 | **无法推导**，按声明顺序 |
| `completeCurrentSwap` | 331 | **无法推导**（被 backend 调用，非 override） |
| `applyStateRequest` | 332 | **无法推导**（被 backend 调用） |
| `getDisplayDimensions` | 320 | **无法推导**（被 backend 调用） |

无法推导项（已在 builder 报告里逐条列出，未按 iPadOS 17 数值替代）：

- 上述 5 个入口的真实 8796 槽位；iOS 17 的参考槽位（184/188/213/249/290/295/296/301/337）与
  16.5 槽表不在同一段，不能直接搬；
- 请求布局 `kRequestRect0/Rect1/Masks/Options/Dims/Surfaces`
  （暂为参考值 17/81/792/804/816/2624）；真正能确认它们的原始方法是
  同一批未具名槽；
- 模式字段偏移 `+5808/+5812`、pending request `+5480`、vsync client 队列
  `+5592` 等 iOS 17 对象内偏移。8796 对象只有 0x1660 字节，
  `+5808/+5812` 已越界，所以 header 里 `installBootDimensions` 改为拒绝写入，
  `pendingSwapRequest/activateOnlyPendingSwap/queuedAfter` 安全返回空；
- `startHardware` 的真实语义（16.5 里没有同名/同义字符串可对）。

## 5. 构建命令（全部走锁）

```sh
# 第一遍：reference candidate
UNIXNU_DIAGNOSTIC_AMFI=1 XNU_NATIVE_PAN=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=a6cefefc \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel -D /opt/in2020/ufs52b-dev \
  --os ios-16.5-20F66 --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y -j 6 --data-ramdisk /opt/in2020/payload/data.dbr

# 复制 candidate 后，第二遍：force_load 显示 archive
UNIXNU_DIAGNOSTIC_AMFI=1 XNU_NATIVE_PAN=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=a6cefefc \
  /opt/in2020/build-lock.sh /opt/in2020/UniXNU kernel ...（同上）

# payload
UNIXNU_DIAGNOSTIC_AMFI=1 XNU_NATIVE_PAN=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=a6cefefc NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/in2020/UniXNU payload -D /opt/in2020/ufs52b-dev \
  --os ios-16.5-20F66 --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y -j 6 --data-ramdisk /opt/in2020/payload/data.dbr \
  --trust-cache /opt/in2020/boot/ufs50-trustcache.v2 --uefi /opt/in2020/uefi-instantnoodlep \
  --kernel-arg kona-skip-ignition=1 \
  --kernel-arg offline-legacy-register=1 --kernel-arg offline-legacy-gop=1 \
  --kernel-arg offline-legacy-unit-scale=2 --kernel-arg offline-legacy-pm=1 \
  --kernel-arg offline-legacy-phase=4 --kernel-arg artwork-display-gamut=sRGB \
  --kernel-arg build-tag=ufs52y

# boot image（沿用已验证的 ADT fdt.dtb）
python3 ./unixnu bootimg -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --out /opt/in2020/out-ufs52y --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb -o /opt/in2020/boot/boot-ufs52y.img
```

最终参数行：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1
kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1
offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2
offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB
build-tag=ufs52y -v debug=0x14e -no_slto_panic kextlog=0xfff
native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

`offline-legacy-unit-scale=2` 依据官方 sirius 页；若 1125×2436 的逻辑尺寸仍
不对再试 3（未在本轮试）。

## 6. 四个 md5

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs52y.img`** | **`9923f154e7f83a1f3c733efd9904fc50`** | `09d70cf5bb9d0a982eac17dab051df6420af202ea9181b9d654977a9db601a1c` | 139,321,344 |
| `out-ufs52y/…/kernel/kernel.macho` | `6e3c00ac3dc8df0746aff7cada8a147a` | `67092920582e82f943604a6849e653f660749e73ee66498ee4cc048aa2728681` | 56,176,640 |
| `out-ufs52y/…/payload/payload.img` | `5e7521d9184f2f30f1ec6436eaed8ec1` | `8d78f5b7ef1ab34205de2854bcc72cdabb2572a27d9977c4f9f79da97d2b0ad0` | 134,217,728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67,704 |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改
（`58456fb4…`）；ADT `fdt.dtb`（900,355 B，sha256
`d4d09598…`）；payload 内 ADT `01f3780c…`。

## 7. 上机期望

启动后应能按顺序看到（全部以 `kona legacy-display:` 开头）：

```
kona legacy-display: late archive linked (8796 official recipe)
kona legacy-display: preModLoad=0x…
kona legacy-display: postModLoad=0
kona legacy-display: allocate=0x…
kona legacy-display: class=NativeLegacyDisplay size=0x1660
kona legacy-display: init=1
kona legacy-display: registered (NativeLegacyDisplay)
kona legacy-display: IORegistry NativeLegacyDisplay present class=NativeLegacyDisplay path=IOService:/…
kona legacy-display: IORegistry IOMobileFramebufferLegacy present
```

`postModLoad=0` 说明 `NativeLegacyDisplay`/`IOMobileFramebufferLegacy`
元类注册成功；随后 `registration observed`、`gop mapping`、`pm`、`user
client`、`validation/transfer/retirement` 会按实际路径继续打印（各限次）。

上机时要特别看的三点：

1. 若某条路径落到 `backend guard slot=N`，说明落进了未被 `NativeLegacyDisplay`
   覆盖、也未绑定的原始叶；N=177/287/330/333 之外的值会暴露本轮推断槽的偏差；
2. 推断槽（320/331/332/334–337）若被原始代码以不同签名调用，可能先触发
   panic 或 `init=0`；这正是报告里列出的“无法推导项”，需要下轮按实际
   调用点回归；
3. 本轮 `installBootDimensions` 拒绝写入、`pendingSwapRequest` 返回空，
   因此即使 register 成功，第一帧的尺寸/交换路径也可能不完整；面板在
   backend 真正 start 之前仍由 UEFI GOP 画面驱动（`zzz-display52` 的
   color-bar/backlight 诊断也保留）。

## 8. 改动文件

- `board.toml`：`[components] include += GopFramebuffer`；
  `[os_overrides."ios-16.5-20F66".kernel] archives += build-gop-legacy-display.py`
- `configs/instantnoodlep_defconfig`：`CONFIG_XNU_NATIVE_LEGACY_DISPLAY=y`
- `scripts/build-gop-legacy-display.py`（新增，8796 等价 builder）
- `scripts/LegacyDisplayProbe.cpp`（新增，板级 `native_legacy_*` 钩子与 probe）
- `patches/xnu/zzz-display-identity.patch`：改为调用官方
  `native_legacy_display_probe()`，并提供 weak 空实现保证无 archive 时也能链
- `patches/xnu/series`：移除 `zzz-display-classchain.patch`、`zzz-bbstr.patch`
- `dts/instantnoodlep.dts`：撤销 disp0 实验节点（回到官方 ADT）
- 删除 `kexts/kona-legacy-backend/`（自制 subclass kext 实验）
- `docs/boot-ufs52y/`：生成的 header、original-bindings.S、build-report.json
- `docs/boot-ufs52y.md`、`docs/boot-ufs52y.json`
