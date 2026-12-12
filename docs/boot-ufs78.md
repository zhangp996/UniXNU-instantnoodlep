# boot-ufs78：completion 门控默认 0（恢复稳定）+ panic 帧符号化

ufs77 的真实 completion 又触发 pc=0；ufs76（stub）稳定。ufs78 把 completion
放在 boot 参数门控后，默认 0 = ufs76 stub。未刷机。

## 1. 门控

- `collectCompletionReports` 首次调用解析 `kona-completion` 并缓存；
- 默认 0：
  - `if (count) *count=0; return kIOReturnUnsupported;`（与 ufs76 相同）；
- 1：真实实现（`mach_absolute_time` words0，`+0xD10/+0xC48`，日志，返回成功）；
- payload 显式传 `kona-completion=0`。

反汇编：
```
ldr w8,[x23,#0xcc0]; cbz w8, stub
stub: mov w0,#0x2c7; cbz x21; str wzr,[x21]; ret
enabled: bl mach_absolute_time; ldr x9,[x22,#0xd10];
         ldr x10,[x22,#0xc48]; cbz x21; str w10,[x21];
         bl IOLog; mov w0,#0; ret
```

## 2. panic 帧符号化

| 帧 | 符号 |
| --- | --- |
| 0xfffffff007a09ca0 | `panic_with_thread_kernel_state` |
| 0xfffffff0074153c0 | `sleh_synchronous` |
| 0xfffffff0074145a4 | `fleh_synchronous` |
| 0xffffff8000000000 | unbacked/bad frame |
| 0xfffffff0076d7344 | `bsdinit_task` |
| 0xfffffff00772acf8 | `bsd_ast` |
| 0xfffffff00727c0b4 | `ast_taken_user` |

panic 是 bsdinit task/AST 路径的同步异常（audit 之后），pc=0 的间接调用
x8 是 mach-time 类值；完成路径成功但 SwapInfo/dispatch 不完整，下游把
时间值当回调/指针用。门控默认 0 恢复 stub。

## 3. completion 实现的地址审计

- 只写 `*count`（x21，先 `cbz` 判空）；与 stub 写的同一指针；
- 读 `+0xD10`、`+0xC48`（只读）；
- 无函数指针调用、无 `+0x108` 写；
- 崩溃在 return success 之后的下游，而不是本方法内部。

## 4. 保留

/vram、IOFB、isMainDisplay、registerService、user client、swap、gc、
8 核 SMP、安全闸、HID/端口/caller/bootstrap 诊断。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs78.img`** | **`7b42cb7a096b6773d433fa3cac3a587c`** | `6b89a62feb2dc3ea7a7bad922a08934c4fa58b4f67ab5b60b198a90f1fd4ea8f` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `3de75e7eb4e54ab0ecbd14e6059ce461` | `dff5f702b7593a97f419a10dcce4b59bd737aad421a97cf9f8d0dc5b484f7f10` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `8a3f3af28ed2ff7524828694e261161a` | `da7e09eb3e197e99c0d6e487fd4d8adfa6cc2f1832f0a3f851df0295836f09ad` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`a2c77820fad93d03afa6f25e0d17a268742a32db4cc3e8c63402132c643e26d7`；ADT sha256：
`fac49a052ea6e2cf72d35c9423e2ad7d24f57f3b2b199aa12cbad8f907072f8b`；显示 archive sha256：`e26a0f49a17688c31559bec8c4fdb8a5e85cc2ecb59997c587ebb7ea904060a2`；probe 源 sha256：
`76c0a70e726671ea74a2740ab4f7591ad062b08b195a99fba28a824f4eaec8e8`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`b93351411a69dd72b09919a1bbf1190082a880ddb57fd41135fab11c128b923e`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-completion=0 build-tag=ufs78 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- ufs78 默认（completion=0）稳定无 panic、FB OPEN/userland 正常；
- completion=1 才进入会崩的下游路径，需先补完整 SwapInfo/dispatch；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
