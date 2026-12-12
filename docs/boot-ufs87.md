# boot-ufs87：getProperty 只读打点 + 属性表 dump

ufs86 结论：backboardd 主机无二进制、方向 3 定性完成（从未走到显示枚举）。
ufs87 改为属性键级观测，直接抓 pid 89/backboardd 读了哪些键。未刷机。

## 1. getProperty 打点

`NativeLegacyDisplay` 覆盖：
- `getProperty(const OSSymbol *)`
- `getProperty(const char *)`

每次读取调用 `kona_fbprop_log(key)`（probe 导出）：
- `current_proc` / `p_pid` / `p_comm`；
- `pid > 0` 才打印，限频 64；
- 格式：`kona fbprop: pid=… comm=… key=…`；
- 之后仍调用 `IORegistryEntry::getProperty`，行为不变。

## 2. 属性表 dump

probe 在 `kona_pending_display = display` 后一次性 dump 已知键：

`IOClass`、`IOFramebuffer`、`IOFBWidth`、`IOFBHeight`、`IOFBRowBytes`、
`IOFBSize`、`IOFramebufferUnit`、`IOFramebufferOnline`、`displayType`、
`IOFBDisplayMode`、`IOMobileFramebuffer`、`IOFramebufferService`

日志：
```
kona fbprops: begin class=…
kona fbprops: key=IOClass obj=0x…
…
kona fbprops: end
```

## 3. 判读

- `kona fbprop: pid=89 … key=…` 出现 → 直接得到 loader 依赖的属性键；
- pid 89 一个键都没读 → 它只靠 IOService 匹配存在性，方向转"通知/存在性"；
- 同样可看 backboardd（pid 55）读取的键。

## 4. 保留

ufs85 稳定行为：family `+0xD10/+0xC48` 推进、deferred swap、TEST FRAME、
/vram、IOFB、isMainDisplay、registerService、client 拦截、gc、8 核、
安全闸；`kona-completion` 默认 0。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs87.img`** | **`6402a3fb44f848ee61f12d337f4d5303`** | `edb17821e9be900bd631553a66ecaff2fea4cc522bd991cd801a2e372b24186a` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `f27bb46f5a397adaf4c768efa1280931` | `f447989dd93919132c933e8613fdac0b717b1a9055191e6d6b314a06fb72f17a` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `17abc32be6179e3bf559203d52b4302e` | `518a55eafccc7526caacf69b258266cac4c8d74e68938c825f53638657a228a5` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`7f5de79e9c9b45da9cd94e06334f024c2f3b3ee5a3d5ea088a8b02f5a6ef67ac`；ADT sha256：
`305350ca45241e77c8ced55a90810e8bc1d70a08743d01afefd469da3ed63aa7`；显示 archive sha256：`04cd64b799f6c6344f60a8931786a10cfca9acaa884eed3596e8814b2b87f68d`；probe 源 sha256：
`9e321c806815c0d72e9b18b664bbd94a5e198448e783b860e6130bc62038aff1`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`8736a4141ae97cc6bf5ff31974b7876b6ea2d9d37b0ce67807b8c972ad2bb950`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-swap-start=20 kona-completion=0 build-tag=ufs87 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- 得到 pid 89/backboardd 的属性键清单，或确认它们一个键都没读；
- 默认 `kona-completion=0` 稳定；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
