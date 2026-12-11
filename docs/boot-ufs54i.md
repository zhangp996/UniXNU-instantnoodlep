# boot-ufs54i：backtrace PACized 帧不再断言；保留首屏 IOFramebuffer 0

回答 PAC/ptrauth 检查：

- 断言原文是 `osfmk/kern/backtrace.c:82` 的
  `(uintptr_t)(int32_t)addr_delta == addr_delta`，**不是** ptrauth/PAC 专用断言，
  是 `BTP_KERN_OFFSET_32` 的符号扩展检查；
- 但 `backtrace.c` **确实** `#include <ptrauth.h>`，并对 `ret_addr`/`fp` 用
  `ptrauth_strip(..., ptrauth_key_return_address)` /
  `ptrauth_key_process_dependent_data` strip（140/519/540/550 行）。arm64
  （非 arm64e）内核里 `ptrauth_strip` 是 **NOP**，所以 arm64e/PAC 化的帧会
  原样保留，第一次失败点就是这条符号扩展断言；
- `0xffffff8000000000` 的低 48 位不匹配 `vm_kernel_stext`，它是**PAC 化/坏
  unwind 帧**的形态，不是普通 canonical kernel text 指针；
- SCTLR：`proc_reg.h` 定义 `SCTLR_PACIA_ENABLED`(31)、`PACIB`(30)、
  `PACDA`(27)、`PACDB`(13)；ARM64 内核的 `SCTLR_RESERVED`/`pinst_set_sctlr`
  没有置这些位，构建也是 `ARCH_CONFIGS=ARM64`，所以 arm64e kext 的 PAC
  指令是 NOP；剩余风险是 **chained-fixup auth 指针**因 `ptrauth_strip` 为
  NOP 而保留（预链接工具没有 ptrauth 签名步骤）。

## 最小修正

把 arm64 分支的 `assert` 换成 x86_64 已有的 **sentinel 回退**：
`addr_delta` 超出 int32 时，打包 `_backtrace_pack_addr` sentinel，不再断言。
这样 PAC 化/坏帧不会再触发 `backtrace.c:82` 断言。根 panic
（`pgz_protect` 的 registry child-iterator/OSArray 路径）由 ufs54h 的
`IOFramebuffer=0` 处理；ufs54i 同时保留。

## 保留项

- ADT `/vram`、原厂槽 285/320/332、`applyStateRequest` 传 `+0x13c8`
  surface、IOFBWidth/Height/RowBytes/Size、IOFramebuffer=0、运行时 vtable
  扫描/零槽 guard、安全闸。

## 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs54i.img`** | **`2072b827548e339e8e002670a5ef925d`** | `f9c41a94270626db617c310ee8f1366d067be5f0226da7e8c1f6460c3e238b30` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `cfbb126e159db8aaff8b6a3ccbf636c3` | `dd8ba9e5df478d19daa0a5ddde9b8d31ca96721e0f861054d4f6e02c3d40fdbf` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `747b155c3bdb5efc6a6e3dd09a89c8fd` | `71dae0d75b096d9b3651dc48cc107bb429e84543e4895c7f4fbe946362ff4adc` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`760a5a016565346c03d3b394d5e0bbd19b70ab47cfa42dcca94701a29eefc62f`；ADT sha256：
`2b2f82fd95d26183e86635d4ae73d6da41c955a1d7e2694952857baa99bf93c1`；显示 archive sha256：`180e6bef2a530ab0489d1d8f9e3a8083406353bec3aaa9f52fa91862753858a4`；probe 源 sha256：
`621468305558b99960d2d7ae54a19b8549a1cd69f6f06ab58bbfc7cbf88f3bfe`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs54i -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 判据 / 边界

- `backtrace.c` 断言不应再出现；若根 panic（`pgz_protect`）仍在，说明
  `IOFramebuffer=0` 仍让 IOKit 进入 registry/framebuffer 路径，下一步把
  `IOFramebuffer` 留空、只发几何；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
