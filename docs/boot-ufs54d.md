# boot-ufs54d：slot 332 applyStateRequest 缺 surface 参数，x3 残留 0x100000

用 ufs53z 的 9 帧 panic 链离线逐帧符号化后确认：panic 不在 slot 285/320，而是
`NativeLegacyDisplay::start` 调 family **vtable slot 332 `applyStateRequest`**
（`0x4e4f548`）时**没有传 x3**；x3 残留上一条 1 MiB 分配（`w1=0x100000`）的
size，family 把它当 IOSurface 指针去 lock，于是 `0x4c869bc ldr x0,[x0,#0x80]`
崩溃。ufs54d 给 `applyStateRequest` 补 `void *surface`（x3），调用处传
`this+0x13c8` 的 default surface。未刷机。

## 1. 9 帧地址 → 符号 → 偏移

| frame | 地址 | 符号 | 偏移 |
| --- | --- | --- | --- |
| 1 | `fffffff007a034a0` | `panic_with_thread_kernel_state` | +0x19c |
| 2 | `fffffff0074122b0` | `sleh_synchronous` | +0x13a8 |
| 3 | `fffffff0074105a4` | `fleh_synchronous` | +0x28 |
| 4 | `fffffff004e4edf4` | family helper `0x4e4ed64`（无符号，调 `0x4c869ac`） | +0x90 |
| 5 | `fffffff004e4edf4` | 同一 helper（第二帧/异常帧） | +0x90 |
| 6 | `fffffff004e4f594` | family slot 332 `applyStateRequest` `0x4e4f548` | +0x4c |
| 7 | `fffffff0079d3b28` | `NativeLegacyDisplay::start(IOService*)` | +0xf8 |
| 8 | `fffffff0079d96d4` | `native_legacy_display_probe` | +0x8a8 |
| 9 | `fffffff00727f8cc` | `kona_display_probe` | +0x2b4 |

配合 pc/lr：`pc 0x4c869bc`（`ldr x0,[x0,#0x80]`）、`lr 0x4e4edf4`。

## 2. 调用路径

```
kona_display_probe            0x727f8cc +0x2b4
  native_legacy_display_probe 0x79d96d4 +0x8a8
    NativeLegacyDisplay::start 0x79d3b28 +0xf8
      family slot 332 applyStateRequest 0x4e4f548 +0x4c
        family helper 0x4e4ed64 +0x90
          IOSurface lock 0x4c869ac → fault 0x4c869bc (x0=0x100000)
```

## 3. 0x100000 的传播链

1. `NativeLegacyDisplay::start` `0x79d3ac8`：
   `mov w1,#0x100000; mov w2,#4; bl 0x78dba64` — 1 MiB phase-1 latch-ring 分配；
   调用后 **x3 没有被设置**。
2. `0x79d3b10..0x79d3b24`：
   `ldr x8,[this]; ldr x8,[x8,#0xa60]`（slot 332）；`add x1,sp,#0x20`（state）；
   `mov x0,this; mov w2,#0`；`blr x8` — **仍未设置 x3**；x3 = 0x100000（上一条
   分配 size 的残留）。
3. family slot 332 `0x4e4f548`：`str x3,[sp]`；`ldr x1,[sp]`；用 request 的
   `+0x358/+0x290` 算 x2/x3，**把 0x100000 作为 x1** 调 `0x4e4ed64`。
4. `0x4e4ed64`：`ldur x0,[x29,#-0x40]`（0x100000）；`mov w1,#1`；
   `bl 0x4e5d1f0` → `0x4c869ac`；`0x4c869bc ldr x0,[x0,#0x80]`，崩。

根因：family slot 332 的 ABI 是 `(this, request, index, surface)`，第四个参数
在 **x3**，是 IOSurface 指针；我们 inferred 的签名
`applyStateRequest(request, force)` **没有 surface**，所以编译器没传 x3。
官方 driver 的 `announcePoweredByFirmware()` 调用原本正是
`applyStateRequest(&request,false);`。

## 4. 最小修正

- `OVERRIDE_SIGNATURES['applyStateRequest']` 改为
  `int applyStateRequest(OriginalLegacyStateRequest *request,bool force,void *surface)`；
- `announcePoweredByFirmware()` 的调用改为
  `applyStateRequest(&request,false,*(void **)((char *)this+0x13c8));`
- 编译后调用点出现 `ldr x3,[x19,#0x13c8]`（地址 `0x79d3b10`）；
- family slot 332 仍是原厂 `0x4e4f548`，它拿到的是 base slot 285 在
  `startDisplay` 里写入 `+0x13c8` 的 default surface；`announcePoweredByFirmware`
  在 `startDisplay` 之后调用，所以该字段已就绪。

这比“让 swap 路径短路”证据更充分：slot 332 明确要 surface，且我们已有
`+0x13c8` 的 default surface。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs54d.img`** | **`9fc55d1aff2fc14597e0ef3fcde8ba17`** | `9f557e7ae1f88e929139490ac51a289fa63dbfeb8c0fc099d2555de99a80725e` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `a12278aeacffc657ad151d6ffc3e2453` | `98ce1cdaea046102bb397fedf37828169b7d39d18f20dc022568d9722974e695` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `f4068a7c5c47e40ae242bfb934dcf290` | `aee85b534a97142abb43d18add597597ca93333f92710a068ede16403e7758c3` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`badf8ddfe53fcd1688a5a0e5b18bb4e5be8669fecf9aabdc0aa61e22405b6aac`；ADT sha256：
`9ac58e51a30b750afe9266cac7ad1d96bb9005dbc055eddab622069393c03d83`；显示 archive sha256：`124a86af7c46c3c4151c069878363005736c3c2b3b6e8a1bd71492cda9ef3e17`；probe 源 sha256：
`22db8d703d43d96ac045c78588d9d5ca326c6823ecfd06cd964a5d6af44c1dd8`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs54d -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 保留项

- ADT 根 `/vram`、原厂槽 285 `0x4e4ea10`、槽 320 `0x4e48fd4`、槽 332
  `0x4e4f548`；
- pre-start 平台字段/服务/fromPath/表/lookup 只读打印；post-start `+0x13c8`；
- 安全闸；官方参数、init 21/188/274/335、ignition/Data/carrier/trust cache/
  诊断 AMFI；`kona-legacy-register=0`。

## 7. 边界

- 本轮只本地构建，**未刷机**，`hardware_tested=false`；
- 若 start 仍失败，post-start `+0x13c8` 会打印实际 default surface 值。
