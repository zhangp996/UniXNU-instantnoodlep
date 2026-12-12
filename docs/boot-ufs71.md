# boot-ufs71：放宽 reply 捕获 + 依赖 daemon exec/exit

ufs70 抓到 58 条 send 服务名但没有 reply（id 配对未命中）。ufs71 不再依赖
配对：**所有 pid=55 的 receive 方向消息都打印** id/rv/bits/w0/name，并继续
按 id 关联 send 名字；同时追踪 runningboard/hid/logd/cfprefsd/asl 的
exec/exit。未刷机。

## 1. 放宽 reply

- receive 判定：`MACH_MSGH_BITS_REMOTE == 0`（或 bits 不含 send）；
- 每条都打印：
  `kona bootstrap: pid=55 id=… state=reply rv=0x… bits=0x… w0=0x… name=…`
  - `name` 由 pending 表按 `msgh_id-100`/同 id 关联，找不到为 `-`；
  - `rv` = MIG reply 的 word1（mach_msg2 在 data+4，legacy 在 msg+28）；
  - `rv != 0` 额外打印 FAIL；
- 限频 128 条。

## 2. 依赖 daemon exec/exit

- `kona_exit_note_exec` 新增：
  `kona job: dep exec pid=… path=…`（runningboard/backboard/logd/
  cfprefsd/asl）；
- exit 观察名单新增 `runningboardd`、`iohideventsystem`、`logd`、
  `cfprefsd`、`aslmanager`，并打印：
  `kona job: dep exit comm=… status=0x… xsig=… xcode=…`。

## 3. 服务提供者（按名字）

- `com.apple.runningboard` → `/usr/libexec/runningboardd`
  （launchd job `com.apple.runningboardd`）；
- `com.apple.iohideventsystem` → `/usr/libexec/iohideventsystem`
  （launchd job `com.apple.iohideventsystem`）；
- 若这些查找 `rv != 0`，报告直接指向对应 daemon/job 未运行或未发布。

## 4. 保留

ufs68/69/70 的 HID 匹配、caller、端口 kotype、FB OPEN、swap、gc、
/vram、IOFB、isMainDisplay、registerService、user client 拦截、
boot-ui-focus、8 核 SMP、安全闸。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs71.img`** | **`adf861e8824602a2468dac846273d2ed`** | `2d1bdf69447975b4a53e51ad797e293e68787f99388b9d40de3627465122fd45` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `24b7bba36650893b309fd0dc037811ab` | `5219fbef4b45d2d3520d8c9b0c25203d5d62c142b02c2213ec5d3ab757d593d4` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `88491a3e1753352998603ebbf52b3621` | `a7f60f12cbc85669470d65a1b7f79785a9b7e2ac5c26ca26972f6b9e4aaef132` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`404eaeadfef53944f7cb2cd809cf7c7eb3b8a4d3b8624b372369855150b2d892`；ADT sha256：
`2b7ded39d16b63ea6aa6ec8567655088867dd534bbcae7097d44ee026ee6ca7f`；显示 archive sha256：`1370666c446e4bfd7234eb5aa9054f48e0a0af1c2620caa2a76b699e0ddb2334`；probe 源 sha256：
`78d84c439cce162fbd87a416fe0490d731fa119a937c36f57876cabe603a8085`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 build-tag=ufs71 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- 出现任何 `state=reply rv=0x…` 非 0 / `FAIL` → 缺失服务；
- `kona job: dep exec`/`dep exit` 给出依赖 daemon 是否运行；
- 若所有 reply 都 0，说明 backboardd 的 bootstrap 查找全成功，它在等别的东西；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
