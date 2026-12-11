# boot-ufs54g：vtable 0..337 全量扫描 + 零槽 null-guard；IOFramebuffer 改为数值

ufs54f 发布 IOFB 属性后出现 `pc=0`/`lr=0`。离线扫描最终 kernel 的
`__ZTV19NativeLegacyDisplay` 槽 0..337：**zero count = 0**，且原厂非 0 而我们为 0
的槽也是 **0 个**；285/320/332 都是原厂地址。也就是说这次 pc=0 **不是**这 338 槽
里的空项。ufs54g 仍按任务加运行时扫描与零槽 guard（有 0 才复制 vtable 填充），
并把 audit 报 `<non-number>` 的 `IOFramebuffer` 从 bool 改为数值 1。未刷机。

## 1. 静态 vtable 扫描

| 项目 | 结果 |
| --- | --- |
| slots 0..337 | 全部非 0 |
| zero count | **0** |
| family 非 0 / ours 0 | **0** |
| slot 285 | `0xfffffff004e4ea10` |
| slot 320 | `0xfffffff004e48fd4` |
| slot 332 | `0xfffffff004e4f548` |

因此 `pc=0` 不来自 class vtable 空项。运行时仍会打印
`kona legacy-display: vtable scan slots=338 zero=N`；若 N>0，把 vtable 复制到
可写内存，把 0 槽填 `kona_vtable_null_guard`（打印 `vtable null-guard called`
并返回 0），再替换对象 vtable 指针。当前构建预期 `zero=0`。

## 2. IOFramebuffer 类型修正

ufs54f audit：

```
kona audit: registry IOFramebuffer=<non-number>
IOFBWidth=1080 IOFBHeight=2376 IOFBRowBytes=4320 IOFBSize=10264320
```

audit 明确把 `IOFramebuffer` 当**数值**读；ufs54f 的 `OSBoolean true` 被报
`<non-number>`。ufs54g 改为 `OSNumber 1`，日志变为
`... size=10264320 IOFramebuffer=1`。这是属性齐全后 `pc=0` 更可能的直接原因：
IOFit/backboardd 按数值读 `IOFramebuffer` 时才继续走 framebuffer 路径。

## 3. 保留项

- ADT 根 `/vram`；原厂槽 285/320/332；`applyStateRequest` 传 `+0x13c8`
  surface；IOFBWidth/Height/RowBytes/Size 数字；安全闸；
- 官方参数、init 21/188/274/335、ignition/Data/carrier/trust cache/诊断 AMFI；
  `kona-legacy-register=0`。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs54g.img`** | **`f2dd5c56353de154fb23237bcfa6f61a`** | `82492c29b4c52b1e2b383243884e401af057106af7e6320c4ff6f21d12cc7564` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `f4c593ebb4af9ab92333507947ac7805` | `ce7ce0413ff24b858f855bcc122d348f1a49d7d6e72bf926b90e803fe0635e25` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `b178f490191095b39f9cccb7ff0a8dd0` | `29bcd0bd872fd53e848aaf8c1de7a87244cb96a7e16478b0964bd79bef665fd3` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`668f78a9cbabb37652309d72aa6ef03df798508295465061a41b71d86e60554b`；ADT sha256：
`f9f1d2404098585de5fa638bdd268e86601b5e060851866209ad6ff8c4edc6bf`；显示 archive sha256：`79e735239cb40c2e9a68fe022b297775602568ad25d84e18a0fddbcca139c1a0`；probe 源 sha256：
`7b6d3e29db4ed078e88e6d28e8d45f089cf88c9ef75cac842855c75799517d88`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs54g -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 运行时 `vtable scan ... zero=0` 应出现；若某 guard 被调用，会打印
  `vtable null-guard called`（本轮静态表无 0，预期不出现）；
- audit 的 `IOFramebuffer` 应显示 `1`（不再是 `<non-number>`）；
- 目标仍是不再 pc=0；若仍崩，下一步按 `pc/lr` 的实际调用对象（很可能不是
  这 338 槽，而是 user client/IOFit 路径）继续定位；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
