# boot-ufs81：ufs80 基线上 kona-completion=1（iOS SwapInfo）

ufs80 实机已确认用户态恢复（boot task 42、check_np OK 956、fb OPEN 3、
swap 205、TEST FRAME 正常、8 核、无 panic）。ufs81 只在 ufs80 上把
`kona-completion` 设为 **1**。未刷机。

## 1. 保留 ufs80

- swap 线程 deferred：probe 不启动，1 Hz watchdog 在 t>=20 启动；
- 静态 TEST FRAME、/vram、IOFB 几何、isMainDisplay、registerService、
  user client 拦截、gc_enable(FALSE)、8 核 SMP、安全闸、诊断；
- swap 线程不写 VBL/时间字段。

## 2. completion=1

- `collectCompletionReports` 首次解析 `kona-completion`；
- =0 仍走 ufs76 stub（`count=0`、`kIOReturnUnsupported`）；
- =1：
  - `words0 = mach_absolute_time()`（非 0）；
  - `words1 = this+0xD10`（8796 时间）；
  - `words2 = this+0xC48`（8796 计数）；
  - 6 项 SwapInfo ring + 日志：
    `kona display: completion id=… n=… words0=… words1=… words2=… rv=0x0`；
  - 返回 `kIOReturnSuccess`。

## 3. 验收（需实机）

必须同时满足：
- `panic=0`；
- `check_np OK` 出现；
- `Doing boot task` 出现；
- completion 返回 0 且 `words0 != 0`；
- 观察 `kona fbclient: sel=3/4/5/6` 或 `comm=backboardd` 的 OPEN。

如果 completion=1 又导致无用户态/panic：立即回到 completion=0，并在报告中
指出冲突点。已知风险：completion success 之后的 downstream 间接调用
（ufs77/79 的 pc=0）；deferred swap 消除的是 boot 期干扰，不消除该下游路径。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs81.img`** | **`4078c5bea240abded0544332378947f8`** | `cb5bcc6eaed5982ca9578c99b941d976113152a5a62a2331180f94dfdc922b25` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `e28a07076c92040a0bd9cfee0ee4ef5c` | `14147f5955b236570ef0b4c4449e02998c9fa8e48c21f37442e27732353b16f5` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `4c830b0139399304c54d2344852cf217` | `0ccdab6ca506cbdb324b5239804f4674150b2d1451eb7b85021c6926a9fa301b` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`983d8f2ba01c5e9419dfb118d7336d41fd719b286ec75f087e7b41ee95b148cf`；ADT sha256：
`1752a2cb7b97c097b1f043b41bfdec2043246ba15dc1a3a0da4fc51cded7410c`；显示 archive sha256：`f4897c81ca109a54442f285f1c3d31e95920b5dde92153d82efbd289625f022c`；probe 源 sha256：
`9208dffa4701c51206084cf7ef533c5358bbf51e0e6ce1dd919c69d9b6001127`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`84e6f4cf49645035a7cf1b5f9631c0817d4119f36a28fd7e3e62ebcc2b2f498f`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-swap-start=20 kona-completion=1 build-tag=ufs81 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 进用户态（check_np OK + boot task）+ completion 成功（rv=0、words0 非 0）；
- 若失败，回 completion=0，冲突点指向 completion success 后的下游路径；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
