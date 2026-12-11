# boot-ufs53z：移除错误的 slot 320 override，避免把 0x100000 当 surface 指针

ufs53y 已证明原厂槽 285 能建 surface（prepared=1、startHardware 过），但随后
panic：`pc 0x4c869bc ldr x0,[x0,#0x80]`，x0=0x100000（1 MiB 被当 IOSurface
指针），lr 0x4e4edf4 在槽 285 内的 0x4e4ed64 块。离线确认：
**原厂 slot 320 不是 `getDisplayDimensions(uint32_t*,uint32_t*)`**——它是
0x4e48fd4，无尺寸参数，只读 `+0x13c0/+0x1522` 并调 vtable[0x980]。我们之前
把它内联成 getDisplayDimensions，family 以 no-arg 调 slot 320 时，内联把
x1（调用者的 0x100000 size）当指针写，后续 swap 路径把 0x100000 当 surface
指针。ufs53z 移除该 override，槽 320 恢复原厂，driver 改用 GOP globals 取
尺寸。未刷机。

## 1. 0x100000 的来源（地址级）

- `0x4c869bc`：`ldr x0,[x0,#0x80]`，x0=0x100000 → 把 0x100000 当 IOSurface；
- `lr 0x4e4edf4`：在 `0x4e4ed64` 块内；该块把第二个参数存到 `[x29-0x40]`，
  调 `0x4e5d1f0(arg1,1)`（IOSurface lock 路径 `0x4c869ac`）；
- 即 0x100000 是调用者传入的 **x1**，不是合法对象指针。

## 2. 原厂 slot 320 的真实身份

family vtable `0x6023260` 的 slot 320 = **`0xfffffff004e48fd4`**：

```
if (this->[0x13c0] != 0 && this->[0x1522] != 0) {
    call [this+0x13c0] ...;
    this->vtable[0x980](this, 0x39, 0);
}
return;
```

它**没有** width/height 指针参数，不是 `getDisplayDimensions`。我们的
`OVERRIDE_SLOTS` 把它标成 `getDisplayDimensions`（inferred），并生成
`virtual void getDisplayDimensions(uint32_t*,uint32_t*)` 内联；family 以
no-arg 调 slot 320 时，内联把 x0/x1 当 `width/height` 指针，写坏了
调用者传入的 0x100000（size）/相邻字段，最终 swap helper 把 0x100000
当 surface 指针。

## 3. 我们所有内联 override 的写入

| override | 槽 | 写入 |
| --- | --- | --- |
| `getDisplayDimensions` | 320 | 写 `*width/*height`（GOP 宽高）；family no-arg 调用时 x1/x2 是 0x100000/残留值 → **本轮删除** |
| `installBootDimensions` | 非虚 helper | 只写 `kona_legacy_gop_width/height` 全局 |
| `startHardware` | 274 | 写 GOP 全局与 provider 属性；不写 surface 指针 |
| pre-start | — | `+0x1458` width、`+0x145c` height、`+0x14a0` config、`+0x1520` bit0 |
| `getDotPitch`/`getRefreshAttributes`/`kickSwapQueue`/`collectCompletionReports`/`validateSwap`/`supportedFrameInfo` | 188/287/330/333/177/336 | 原厂或 inferred 绑定；不写 size→pointer |

## 4. ufs53z 修正

- `OVERRIDE_SLOTS` 删除 `getDisplayDimensions`（slot 320）与
  `create_default_fb_surface`（slot 285，已由 ufs53y 恢复）；
- 最终 kernel：slot 320 = **0xfffffff004e48fd4**，slot 285 =
  **0xfffffff004e4ea10**；
- driver 里 `getDisplayDimensions(&width,&height)`/`(&bw,&bh)` 改为读
  `kona_legacy_gop_width/height`（由 `installBootDimensions`/startHardware 设置）；
- 保留 ADT 根 `/vram`、原厂槽 285、property-only 服务、pre-start
  fromPath/表/lookup 只读打印、post-start `+0x13c8` 打印、安全闸、官方参数。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53z.img`** | **`00846b53f95d848d589c0c3309b3c2cf`** | `b167ba0359be586b820ce51095bca1aeb357114d8256fe75f02b1482f4c1ef5d` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `71b93fb01b5697378228b83bed5deb1e` | `7adbca6d28f8bcc97015e1e92fc947ac5270513a13019100cd58f8bb214ec66f` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `3a30ce8720f1978b619fe6195a15702c` | `63e0b06b9caed8a106f6c2c29dfc32a2b8e859988b513d7e42018c8614a3bbc6` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`529600191e0f224991fa5b865d955120915558a8d80c4f4e6338927747765f7c`；ADT sha256：
`c2209e17de5991b4bc37cef1fd7fc788fefe6eb77b2342954d643a65b0e04303`；显示 archive sha256：`2916a1caf688965e81ba6074c3264f5bac93e26f91d5adc09a0d55b5b5096cd0`；probe 源 sha256：
`22db8d703d43d96ac045c78588d9d5ca326c6823ecfd06cd964a5d6af44c1dd8`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`6715eb9672e845b03917e92525f219e3c317162dc2c385d05600936792e78ccb`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53z -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 预期日志

```
pre-start platform fields w=1080 h=2376 fmt=0x42475241 gate=1
pre-start fromPath /vram DT=0x... path=... class=IOPlatformDevice name=vram
pre-start table count=1 name=0x... alias=0x... size=0x400
pre-start lookup PurpleGfxMem -> 0x...
default-surface prepared=1
attach(disp0)=1
virtual bool IOMobileFramebufferLegacy::start(IOService *)
slot=335 called (stub)
startHardware ...
registration observed ...
post-start default-surface +0x13c8=0x...
isMainDisplay=...
```

目标：`+0x13c8` 非 0、`start=1`、registry 实例；不再出现 0x100000 被当
surface 的 panic。若仍失败，日志会给出 post-start `+0x13c8` 的实际值。

## 7. 保留项 / 边界

- 安全闸保留；`kona-legacy-register=0`，register deferred；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 槽 320 已恢复原厂、GOP 4 KiB 对齐、只读 `PE_state`；
- 官方参数、ignition/Data/carrier/trust cache/诊断 AMFI；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
