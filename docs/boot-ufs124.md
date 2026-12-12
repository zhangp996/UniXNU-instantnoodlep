# boot-ufs124：触控 stage3 + HID 类验证

显示线冻结，转触控/输入。ufs124 在 S6SY791 现有 stage1/2 上加 stage3 的 GENI
I2C 寄存器快照，并在 probe 里探测可实例化的 IOHIDFamily 具体类。未刷机。

## 1. 触控

- TouchDiag stage3：从 `qcom,i2c-geni` 节点取 0xa94000，`ml_io_map` 后打印
  cfg0/cfg1/m_clk/m_cfg/s_status/irq；
- **未做真实 I2C 传输**：SE clock/power 投票与 GENI 固件序列属于 S6SY791
  驱动，报告中明确标注为未完成/待实现；
- stage1/2 的 DT/TLMM 检查保留；`touch=3` 触发。

## 2. HID

probe `kona_touch_hid()`（`kona-touch=1`）依次尝试：
`AppleUserHIDEventService`、`IOHIDEventDriver`、`IOHIDEventDummyService`、
`IOHIDEventService`（`OSMetaClass::allocClassWithName`）；成功的类
init/attach/start/register 到 `IOResources`，打印 path。
最后一行：`kona touch: i2c=… reset=… fw=… frame=… hid=… path=…`。

## 3. 显示

ufs107 稳定基线：AppleH1CLCD、官方属性、`IOFramebuffer=boolean`、
`kona-custom=0`（不启 swap、不画 logo）、8 核、安全闸、`completion=0`；
参数关键项最前。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs124.img`** | **`d8e5c8788560925556d0c6fc07b12197`** | `576761bc25585d33c5ff430f7f63d0ee9268b3b8ee3f6c401e3a769c2a88f0ca` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `afbb20423a1d8d71b40a446f0df52776` | `28fcbc85e06ad312a155451dd4a263ae94530b78eaddfbe292a5fdda8287b59f` | 56184832 |
| `out-ufs52y/…/payload/payload.img` | `3739c2bb60a127000bf9c0bb0e9210fd` | `7ae43196bbc43cce7d61d5987046f0b928b6b64002a90b016ea32877cf9f1239` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`5bcc873374230d2268a48178b2b1ba034302cbc9e3cb51b38a3f2e70e671356e`；ADT sha256：
`3b1a18c4e4142f959eda13146fbbcff8b842491b965a607a1c2845cb235c8a8f`；payload 内 kernel args：

```
boot-progress=2 qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2 kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-clcd=H1 kona-custom=0 kona-completion=0 kona-touch=1 touch=3 kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs124 -no_slto_panic kextlog=0xfff kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 本地构建通过（本轮已通过）；
- 上机（可选一次）：串口出现 `kona touch:` 行、无 panic、用户态正常；
- 真实 I2C 读帧/固件加载/HID 事件上报尚未完成，报告已标注；
- 本轮未刷机，`hardware_tested=False`。
