# boot-ufs79：iOS SwapInfo 实现（官方块移植尝试）+ 门控默认 0

ufs78 默认稳定，但 stub 路径仍可能让下游用不完整数据。ufs79 尝试把官方
macOS 的 `collectCompletionReports/SwapInfo` 块编进 iOS，并给 =1 路径补
iOS 的 SwapInfo 实现；默认 0 保持 ufs76 stub。**本地构建，未刷机**。

## 1. 官方块移植结论

完整 macOS 块直接 `#if 1` 编 iOS 失败（此前 26 个错误）：缺
`kLegacySwapInfoHeld`、`kLegacyCurrentSwap`、`kRequestDropReasons`、
`kRequestSwapInfoA/B`、`native_legacy_relbufinfo_notify_dispatch`、
`native_legacy_swap_info_dispatch`、`nativeSendAsyncResult`，以及若干
在 iOS 生成头里不是 virtual 的方法（`override` 错误）。这些是 macOS 的
request/notify ABI 常量，不是 8796 的偏移，不能照抄地址。

## 2. iOS 实现

- `collectCompletionReports` 门控：
  - `kona-completion=0`（默认）：ufs76 stub（count=0、
    `kIOReturnUnsupported`）；
  - =1：构造 iOS `SwapInfo` ring：
    ```
    struct SwapInfo { uint32_t swapID,pad; uint64_t words[5]; };
    words[0]=mach_absolute_time();   // 非 0
    words[1]=this+0xD10;             // 8796 time
    words[2]=this+0xC48;             // 8796 count
    ```
    打印 `kona display: swapinfo blob ...`，返回 `kIOReturnSuccess`。
- `+0xD10/+0xC48` 来自 ufs76 的 `completeCurrentSwap` 反汇编；
  **不使用** macOS 的 `+0x108/+0x110`。

## 3. 依据 / 符号

- `+0xD10` time、`+0xC48` count：`IOMobileFramebufferLegacy::completeCurrentSwap`
  @ `0xfffffff004e4f480`（`ldr x9,[x8,#0xd10]`、`ldr x8,[x8,#0xc48]`）；
- `kona-completion` 解析：`NativeLegacyDisplay::collectCompletionReports`
  门控，默认 0；
- 完整 macOS 块常量/ABI 缺口的清单见
  `docs/boot-ufs79/ios-swapinfo-evidence.txt`。

## 4. 保留

/vram、IOFB、isMainDisplay、registerService、user client、swap、gc、
8 核 SMP、安全闸、HID/端口/caller/bootstrap 诊断。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs79.img`** | **`b53ccc3e6ff733bd5ccd8d4dbf55ba5e`** | `58b3547e5a411c5eb36b09f8e39d15337a802f3c4fae0b7cb45e8791d561558c` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `3b2fbf784b5eb194b609bcd8e27318ed` | `8b2ffe005aaeed1aab0b4b7ac62089a6bbf7dbdcf116a6e7f403476a6a8f3f86` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `36d6a40dd5bae4be6842494b7bec5ab6` | `58f723dff946264a58ba0c9d6aa48b7def83bcf3b15d2c592898d68bf1c7590c` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`29ac91478e71105aac66caeef371426b89fa2af00bb75e10c9d8c8c710a654e2`；ADT sha256：
`06e5c1b5ed0109ee9c9f20ab3baccc641d211d513ca9edd867309e095a35e178`；显示 archive sha256：`f59bf3fba9e453b7711985ef2bbf95430fb73521d3c0d35eb7c3bdc9c208a6c1`；probe 源 sha256：
`76c0a70e726671ea74a2740ab4f7591ad062b08b195a99fba28a824f4eaec8e8`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`0a8774c875e1524025691ab5fd00713e136dc203d886a26daa31f531c592ae00`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-completion=0 build-tag=ufs79 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- 本地构建成功；
- 默认 `kona-completion=0` 稳定（ufs76 stub）；
- =1 路径有 iOS SwapInfo 字段实现（words0/1/2 + ring + 日志）；
- 下次上机只测 =1；完整 macOS 块需先补 iOS request/notify ABI；
- 本轮**未刷机**，`hardware_tested=false`。
