# boot-ufs69：真实 syscall 名 + bootstrap 服务名扫描

ufs68 已确认 backboardd 等的是 kotype=0 的普通 mach 端口（XPC/bootstrap），
不是 IOKit 对象。ufs69 做服务名级定位。未刷机。

## 1. 真实 syscall 名

- `kona_sc_name()` 的 default 分支改用生成的 `syscallnames[]` 表
  （`nsysent` 边界检查），因此 375/478/368/75/92 会打印真实 syscall 名，
  不再显示 `?`；
- 最近 8 条 ring 仍按 `kona bb: sc[i] name(code) a0/a1/a2 pc` 输出。

## 2. bootstrap 服务名

`bootstrap_look_up`/`look_up2`/`register` 是 **launchd** 提供的 MIG 调用，
不是本 XNU 树里的内核函数，所以改为追踪 backboardd 发出的消息：

- `mach_msg2_trap`：取 `msgh_id`、`data`、`send_size`；
- `mach_msg_trap`：取消息头指针；
- 对 pid=55 复制前 512 字节，扫描 `com.apple.`，打印：
  `kona bootstrap: pid=55 id=… name=com.apple.xxx state=send`；
- 返回码在随后的 reply 消息里，不在 send；服务名本身就是"缺哪个服务"的
  直接答案；知道名字后按服务名对应 launchd job（内核不能直接枚举 plist）。

## 3. 保留

ufs68 的 HID 匹配、caller pid/comm、端口 kotype 名、`FB OPEN`、swap、
gc_enable(FALSE)、/vram、IOFB、isMainDisplay、registerService、user client
拦截、boot-ui-focus、8 核 SMP、安全闸。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs69.img`** | **`29b4ed6dbe2887a9885ae9d8772be225`** | `9087460432b3919a1565a4fe30677893bea21e8cd176cbc581d10d132258d988` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `c251b0c4338909e6c0e9ecc543bec22e` | `ac06169dab2cad2790035084b4605703d8ea966a19f08174b9b2831202a9af45` | 56090624 |
| `out-ufs52y/…/payload/payload.img` | `45a6d73e0a3f11db5c8c44609546056f` | `4f7cb694d1ad16f98c3074b9ee31d6d46145cca650977ac51fa43d6ce75836e4` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`b9420bfd22a4ce02f71e7deeb61a72037f49d18ce3afe1bb73b381774e9f0c9b`；ADT sha256：
`de441993ec3108dd20cd6b9938c11fc984d779206d30b52bdff458ef336e0a1f`；显示 archive sha256：`1370666c446e4bfd7234eb5aa9054f48e0a0af1c2620caa2a76b699e0ddb2334`；probe 源 sha256：
`78d84c439cce162fbd87a416fe0490d731fa119a937c36f57876cabe603a8085`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 build-tag=ufs69 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- `kona bootstrap: pid=55 id=… name=com.apple.xxx` 出现 → 直接给出缺失服务名；
- `kona bb: sc` 的真实 syscall 名辅助确认它在做 XPC 查询还是别的；
- 若消息是 OOL/描述符、512 字节内没有名字，下一步解析 `msgh_id` 对应的 MIG
  请求体或 reply；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
