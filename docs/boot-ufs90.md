# boot-ufs90：修正 msgh_id 提取 + SpringBoard 所有 receive

ufs89 稳定但 sbxpc 缺少 rv，send id 出现 `0x4000000f` 这类 header bits 值。
ufs90 只修 id 提取与配对。未刷机。

## 1. 从消息头读 id/bits

- `mach_msg2` 的 `data` 指向消息头；
- `msgh_id` 在偏移 **0x14（20）**，`msgh_bits` 在 **0x0**；
- 统一用头里的 id 覆盖传入值，不再从 bits/voucher 猜；
- `sending` 由 header 的 REMOTE 位（低 0x1f）决定，不再用旧 `bits & 0xff00` 启发式。

## 2. reply 配对

- 按 header id 或 id-100 找回 pending send；
- 成功时打印 `kona sbxpc: name=… rv=0x… id=…`；
- backboardd register（req_id 300）打印 `kona bbxpc: register name=… rv=…`。

## 3. SpringBoard 所有 receive

- 只要 `current_proc()->p_pid == kona_springboard_pid`：
  ```
  kona sbrx: pid=… id=0x… bits=0x… w0=0x… w1=0x…
  ```
- 限频 96；
- 即使配对失败也能看到原始 id/bits/rv。

## 4. 保留

- ufs89 的符号化限幅与 `kona-exec-sym=0`；
- ufs88 的 sbxpc/bbxpc 与 post-register 属性 dump；
- ufs85 稳定行为：family `+0xD10/+0xC48` 推进、deferred swap、TEST FRAME、
  /vram、IOFB、isMainDisplay、registerService、client 拦截、gc、8 核、
  安全闸；`kona-completion=0`。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs90.img`** | **`b7270424665494af20bb44d57fb3b4b3`** | `4ac8ee0d82536c7da3d52038a5be2a3839df0c89c5e5cb93da7b682e40ade1fb` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `fc79bd0e2124cc6efbf6b8aa8b601de2` | `3de4e9efbae296d449196de9b77a0b9a76e826f53adae8cdbb9b4f1996708b68` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `38180b981cffa7cabed45b09989d781b` | `5a5ce5743a124b9334d6d8551d18d176bd2e423dabd10f678397d9b15af43fe4` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`c6e7f5fecc2450fc41001910ad7bcb35434bfc0e69580d1eb6a5717fd1ed0d68`；ADT sha256：
`a89a4022f3dcd023bf325041e9d4344855c29dc2c97e92ac855d4ca9660d6b8b`；显示 archive sha256：`cc0ddf5635437c27736e57b8d00dc906fb3730a9adb01f1a3a830305701e06d6`；probe 源 sha256：
`2a66829b57f0c75c4a5818d461b626fd5be8a27d772be35c7a4cc36b911f9c1c`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`8736a4141ae97cc6bf5ff31974b7876b6ea2d9d37b0ce67807b8c972ad2bb950`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-swap-start=20 kona-completion=0 kona-exec-sym=0 build-tag=ufs90 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据

- 出现 `kona sbxpc: name=com.apple.backboard.display.services rv=0x…`，
  或至少 SpringBoard 原始 reply（`kona sbrx: pid/id/bits/w0/w1`）序列；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
