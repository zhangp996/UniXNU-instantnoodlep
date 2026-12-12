# boot-ufs70：bootstrap send/reply retcode 配对

ufs69 已拿到 backboardd 请求的服务名；ufs70 把请求与 reply 配对，打印
retcode，找出失败项。未刷机。

## 1. 配对机制

- 发送方向（`MACH_MSGH_BITS_REMOTE` 非 0）：扫描 `com.apple.` 名字，
  以 `msgh_id` 存入 64 项 pending 表，打印
  `kona bootstrap: pid=55 id=… kind=… name=… state=send`；
- 接收方向：按 `msgh_id - 100`（或同 id）找 pending，读 reply 的
  retcode：
  - `mach_msg2`：body 从 `args->data` 开始，word0/word1 在 offset 0/4，
    取 word1；
  - legacy `mach_msg`：`args->msg` 是 header，在 offset 24/28 取两 word；
  - 打印 `kona bootstrap: pid=55 id=… kind=… name=… rv=0x… state=reply`；
  - `rv != 0` 额外打印
    `kona bootstrap: FAIL pid=55 id=… name=… rv=0x… (w0=0x…)`。
- `kind`：300=register、404=lookup、20737=lookup2，其它 mig；
  原始 `id` 一并打印，便于判断 register/look_up。

## 2. 保留

ufs68 的 HID 匹配、caller pid/comm、端口 kotype 名、FB OPEN、swap、
gc、/vram、IOFB、isMainDisplay、registerService、user client 拦截、
boot-ui-focus、8 核 SMP、安全闸。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs70.img`** | **`a0d2b5aff1463ffeaa11a9063a17aebb`** | `ccb7680c36b6acba58d376f1bcfa74d14f997998b7ed67aa5e94abeb94b2eb32` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `064e64b5879b51fc847e0846f62bb07b` | `30a87feee172538f10e20bae167882b7cb51b26ba934b9dbb1ebc9b309df8222` | 56090624 |
| `out-ufs52y/…/payload/payload.img` | `13674adaeee20d6478b7ea4b922337bd` | `9a57958beb5e822f0acca39485bc019c2c0d58d43e65cf307381c1cabce35771` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`f5f9c30bc18991e26f8e8448aed2cda9469c38f2c14aba4f97e949bf75f6bc9f`；ADT sha256：
`98e7a40a1066104fdf149049152a41362281d25e963c56d338a73aecc698e8d0`；显示 archive sha256：`1370666c446e4bfd7234eb5aa9054f48e0a0af1c2620caa2a76b699e0ddb2334`；probe 源 sha256：
`78d84c439cce162fbd87a416fe0490d731fa119a937c36f57876cabe603a8085`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 build-tag=ufs70 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- 日志出现 `kona bootstrap: pid=55 … name=com.apple.xxx rv=0x… state=reply`；
- 哪个 `rv != 0` 就由 `FAIL` 行直接指出；
- 若 reply 的 id 偏移不是 +100、或 retcode 在 OOL 里，配对行可能缺失，
  需要按原始 id/reply body 再查；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
