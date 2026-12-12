# boot-ufs77：实现真实 collectCompletionReports

ufs76 确认 `collectCompletionReports` 是 stub（返回 `0xe00002c7`）。ufs77 把它
换成真实实现：读本机 8796 的 `+0xD10`（时间）/`+0xC48`（计数），
`words[0]=mach_absolute_time()`（非 0），返回 `kIOReturnSuccess`。未刷机。

## 1. 实现

- 替换 iOS `#else` 的 stub：
  ```
  IOReturn collectCompletionReports(uint32_t swapID, void *, uint32_t *count,
      uint32_t index) override {
      familyTime  = *(uint64_t *)((char *)this + 0xd10);
      familyCount = *(uint64_t *)((char *)this + 0xc48);
      now = mach_absolute_time(); if (!now) now = 1;
      if (count) *count = (uint32_t)familyCount;
      IOLog("kona display: completion id=%u n=%u words0=0x%llx "
          "words1=0x%llx words2=0x%llx rv=0x0\n", ...);
      return kIOReturnSuccess;
  }
  ```
- 不再返回 `0xe00002c7`；`words[0]` 是完成时间（非 0），`words1` 是 family
  时间，`words2` 是 family 计数。
- 反汇编确认：`bl mach_absolute_time`、`ldr x8,[x22,#0xd10]`、
  `ldr x9,[x22,#0xc48]`、`str w9,[x21]`、`bl IOLog`、`mov w0,#0`、`ret`。

## 2. 不再写 +0x108

- swap 线程只计数/画帧/打印 pending/done，不写 `+0x108/+0x110`；
- `+0x108` 在本机 0x1660 布局里不是 swap 时间（LLM-Docs 0x18a0 偏移
  不适用）。

## 3. 保留

VBL 计数打印（不写字段）、IOFramebuffer=OSNumber 0、IOFB、isMainDisplay、
registerService、user client 拦截、swap、gc、/vram、8 核 SMP、安全闸、
HID/端口/caller/bootstrap 诊断。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs77.img`** | **`c8d59dcc1015b48cdbed0bf0a10a923c`** | `723e8abc317e3839ba441fb0f0dc404fd850f6690ad5ec458eab5dde52c9c553` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `18753788aa8b9b72fa2ff8bfefd7e433` | `bfc3e5e7836fe4e085fc919f79da728a1c41ecc1b5813af9dc22958e37e29bf4` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `6639c5b33341ac95beaa2c10a851131a` | `eed2d6d9819649225c6bc7f978e6db96ade0c5a09ea85f5a712633390bef188a` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`316f2f5cbb1a9910e9b9fa889081f31139f12625c7c7e4f76c241a650696e26a`；ADT sha256：
`5232014d05d70298a6782aaf76c93cddccff4be87102e35c2daeb1d43609231d`；显示 archive sha256：`a1939285cceefd83c6528b88c473496c129b34e41f8fb33759025654538ea13e`；probe 源 sha256：
`76c0a70e726671ea74a2740ab4f7591ad062b08b195a99fba28a824f4eaec8e8`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`d78deef60a2c617ada895f680d4ab72f7a032d23acedf1dffef99120cb3e5301`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 build-tag=ufs77 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- completion 返回 0（不是 `0xe00002c7`），`words0 != 0`；
- 出现 `sel=3/4/5/6` 或 `comm=backboardd` 的 OPEN；
- 若 completion 成功但 userland 仍不前进，下一步核对 SwapInfo blob 的完整
  布局/dispatch，而不是继续写 +0x108；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
