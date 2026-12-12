# boot-ufs105：provider 类改为 AppleH1CLCD（备选 AppleM2CLCD）

反汇编 backboardd `0x1000462ac` 证明它只 `IOServiceMatching("AppleH1CLCD")`，
失败再 `AppleM2CLCD`，然后 `IOMobileFramebufferOpen`；我们的
`NativeLegacyDisplay` 永不在白名单。ufs105 加两个子类，用 H1 实例化/发布。
未刷机。

## 1. 实现

- `class AppleH1CLCD : public NativeLegacyDisplay` +
  `OSDefineMetaClassAndStructors(AppleH1CLCD,NativeLegacyDisplay)`；
- `class AppleM2CLCD : public NativeLegacyDisplay` 同样；
- `native_legacy_display_allocate()` 解析 `kona-clcd`（默认 H1），返回
  `new AppleH1CLCD` 或 `new AppleM2CLCD`；
- 原有 `NativeLegacyDisplay` 保留为父类，实现（start/register/IOFB 属性/
  completion/ring 等）全部继承；
- probe 额外 report `NativeLegacyDisplay`/`AppleH1CLCD`/`AppleM2CLCD`。

## 2. payload

- `kona-custom=1`（deferred swap t>=20、TEST FRAME、gc、8 核、安全闸）；
- `kona-clcd=H1`（默认；H1 构造失败时用同一镜像、payload 改 `kona-clcd=M2`）；
- `kona-completion=0`；`-v serial=3`；官方 offline-legacy 参数。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs105.img`** | **`9263ef65c4acc4288710a6a985fa4ffd`** | `a1f7873da46c6ef5dbfc1b8d89f968e8fd5514550e67ca5c25eda866c4fc63ef` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `0bb53c0efa1dc88908e2c9d06010f64d` | `a0f29b3ed8b0e87a93a75cef3601d71feafd16a4b316e2e0e68e02270b3c0b1c` | 56135680 |
| `out-ufs52y/…/payload/payload.img` | `cfcf45340593edc5806f2c1769d7549c` | `ad008fba747d0034e4a2273857254a85fbeb14269dba1d16e9b1c6a01a19cc1a` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`ccfe122fae7129a148c42c41b148a4af920fc981c3c48afeb33f4d2ab36dd2a2`；ADT sha256：
`51b6d91eff5da01fd47e2773e49f33e072b2952233325a46d24818ebbfb17335`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=1 kona-clcd=H1 kona-swap-start=20 kona-completion=0 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs105 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- registry 出现 `class=AppleH1CLCD`；
- `kona fbclient: OPEN ... comm=backboardd`；
- SpringBoard 不再崩 FBSDisplayMonitor；
- 若 H1 构造失败，同一镜像换 `kona-clcd=M2` payload；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
