# boot-ufs112：最小虚拟 HID 服务（验证 HID 前置假设）

纯官方显示对照也不 open；ufs112 发布最小 HID 服务，验证 backboardd 是否因
缺少 HID 前置而不 open framebuffer。未刷机。

## 1. 实现

`kona-hid-dummy=1` 时，board probe 在显示发布后：

- 通过 `OSMetaClass::getMetaClassWithName` 取 IOHIDFamily 的真实类
  `IOHIDEventService` 与 `IOHIDDevice`；
- 以 `IOResources` 为 provider，依次 `init/attach/start/registerService`；
- 打印：
  - `kona hid: dummy class=… init=… attach=… start=… path=…`；
  - `kona hid: registry IOHIDDevice/IOHIDInterface/IOHIDEventService count=… first=…`。

**限制**：本内核树没有 IOHIDFamily 头文件，无法编译 report descriptor /
输入报告；这里按任务允许的退路，只发布真实的 `IOHIDEventService` 节点
（最小前置验证），不产生触摸事件。

## 2. 显示

ufs111 纯官方 + AppleH1CLCD + 官方属性；`kona-custom=0`、completion=0、
官方 offline-legacy 参数。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs112.img`** | **`03395b39d8f96242c856fb0020a10f44`** | `38b70a85713a02b07f76d9a2e0bf4ae8e606af1a46f31950216cc87a9c71d1c7` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `087e47ff9d7efa0fb686d6a2e4633547` | `add2544a496bc789668dab71352224331b136d7b457d4d1dc21351d413f48f0d` | 56152064 |
| `out-ufs52y/…/payload/payload.img` | `22701c0056514c3c215c5df47dcb52a8` | `08544338dfde3938f9f0a5057329505e88e545f41c09b345805e6fedd0fd9c24` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`943ece39f70b1f7474da2fc27903a422b3c8116ede54d1a799a6b5d62737dd15`；ADT sha256：
`e23f78c6fa5ecd189373a8db125de9893773b506c6800a18bce9940f99804eda`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-hid-dummy=1 kona-completion=0 kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs112 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- `kona hid: dummy …` 与 IOHIDEventService count≥1；
- backboardd 是否开始 open AppleH1CLCD；
- SpringBoard 是否不再崩同一断点；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
