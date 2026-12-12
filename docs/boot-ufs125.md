# boot-ufs125：HID start 属性尝试

ufs124 三个具体 HID 类 alloc/init/attach 成功但 start=0。ufs125 在 start 前补
属性并逐个尝试。未刷机。

## 1. 属性

- `ReportDescriptor`（digitizer 最小描述符）；
- `PrimaryUsagePage=0x0d`、`PrimaryUsage=4`；
- `Transport="Virtual"`、`Product`/`Manufacturer`；
- `HIDEventServiceProperties` 字典（同样字段）；
- provider 仍为 `IOResources`，打印 provider class。

## 2. 顺序/日志

`IOHIDEventDummyService` → `AppleUserHIDEventService` → `IOHIDEventDriver` →
`IOHIDEventService`；每类打印
`kona touch: hid <class> alloc/init/attach/start/provider/why/path`；
成功时 `registerService` 并打印 `kona hid: published class=… path=…`。

## 3. 显示

ufs107 基线、`kona-custom=0`（不启 swap/logo）、8 核、安全闸、
completion=0；关键参数最前。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs125.img`** | **`f8f74d226c1e5a48b2973a1137ab00fc`** | `81d79e284e772b10ac1fbbd9145eeda9f31a29c8be6089a854db13de8d829cfb` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `cb73d3fef3b10ad12d7bc17a96b24485` | `0425cad3ab5526d2f7b09be15b16dedccfef7f24ff54ee26e79a55dc5cbef5b8` | 56184832 |
| `out-ufs52y/…/payload/payload.img` | `ca903dae94c063f9a812a72c5c57d18c` | `490205a47f29f4108d89b2e559e854f91a65c30a6ca84c95fd6e3eed632f7f57` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`587beb51439952e5c118b9cda3ddb99458990362bfe41236b9a682b9349f011c`；ADT sha256：
`31bb3e7791b79227c9f4e97187ad20c3c03e35794a6a3ad8e0b5d8068e83caf5`；payload 内 kernel args：

```
boot-progress=2 qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2 kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-clcd=H1 kona-custom=0 kona-completion=0 kona-touch=1 touch=3 kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs125 -no_slto_panic kextlog=0xfff kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 出现 `start=1` + `kona hid: published path=…`；
- 随后 backboardd 是否 open AppleH1CLCD；
- 官方真 HID 层（ShengHidInput）的 ABI/构建分析见
  `docs/input-official-integration.md`；本轮未完成该移植；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
