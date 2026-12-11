# boot-ufs54h：断言原文是 backtrace.c 次生断言；pgz_protect 根 panic，IOFramebuffer 改首屏 0

ufs54g 的 `<fffffff00704fd9b>:82 Assertion failed: ...` 不是 framebuffer 断言，
而是 panic backtrace 打包器的**次生断言**：

```
0xfffffff00704fd9b  "backtrace.c"
0xfffffff00704fe1f  "(uintptr_t)(int32_t)addr_delta == addr_delta"
```

`osfmk/kern/backtrace.c` 第 82 行、`BTP_KERN_OFFSET_32`：某个帧地址 delta 超出
int32（通常是用户/坏帧，如 `ffffff8000000000`），backtrace 打包时触发断言。
根 panic 在它下面。

## 1. 帧链

| 地址 | 符号 |
| --- | --- |
| `fffffff0079f81c8` | `panic_with_options` |
| `fffffff0072788e0` | `_backtrace_pack_addr` |
| `fffffff007278630` | `backtrace_internal` |
| `fffffff007278820` | `backtrace_packed` |
| `fffffff007309994` | `pgz_protect` |
| `fffffff0072ff518` | `zalloc_ext` |
| `fffffff0078848cc` | `OSArray::MetaClass::alloc() const` |
| `fffffff007884b98` | `OSArray::withCapacity(unsigned int)` |
| `fffffff0078e5664` | `IORegistryEntry::getChildIterator(IORegistryPlane const*) const` |

调用顺序（自下而上）：`IORegistryEntry::getChildIterator` →
`OSArray::withCapacity` → `OSArray::alloc` → `zalloc_ext` → `pgz_protect`
（根 panic）→ `backtrace_packed` → `_backtrace_pack_addr` → `panic_with_options`。
即根 panic 是 **registry child iterator 做 OSArray 分配时 PGZ 保护路径**；
backtrace 断言只是随后打包坏帧失败。

## 2. 判断

- ufs54g 运行时 `vtable scan slots=338 zero=0`、没有 guard 被调用，所以根路径
  **不是** 338 槽 class vtable 的空项；
- 是 `IOFramebuffer` 属性让 IOKit 把节点当真正 framebuffer 后，registry/child
  iterator 枚举 + OSArray 分配走进 `pgz_protect`；
- ufs54g 的 `IOFramebuffer=1` 选择了**第二个** index/framebuffer（这里不存在），
  因而触发不存在的路径。ufs54h 改回**首屏 index 0**，这是最小类型/值修正。

## 3. ufs54h 改动

- `IOFramebuffer` 从 `OSNumber 1` 改为 `OSNumber 0`，日志
  `... size=10264320 IOFramebuffer=0`；
- 保留 IOFBWidth=1080/Height=2376/RowBytes=4320/Size=10264320；
- 保留 ADT `/vram`、原厂槽 285/320/332、`applyStateRequest` 传 `+0x13c8`
  surface、安全闸、运行时 vtable 扫描/零槽 guard（zero=0 时不动 vtable）。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs54h.img`** | **`82f637a4c46db25cf2d36bff305deec1`** | `7357fd29024085fb706066c902a50a4dd085b9f47bd31621aa075de9345d1e30` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `625b5f2d30ea4c1c3a22a431e36583ee` | `46bec9193ff758ca577dfddef10c9e3d2522ef34783666460a9cf1a0f42be5fb` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `b3a3e5a29f7ec8ab836468b8b72a7953` | `b55e4c575d43f1710eab0fa527f1f7699bbf54a8f5445566ccaae2eaf1107957` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`c2c24fb371c321cd25c50243e424e934cecd6358d751a65089f4c0fbc8416f78`；ADT sha256：
`d6495f51ac9665b1c91f6c9e05d04aa6f511ad45939e8e0be6bc079cfbb14221`；显示 archive sha256：`180e6bef2a530ab0489d1d8f9e3a8083406353bec3aaa9f52fa91862753858a4`；probe 源 sha256：
`621468305558b99960d2d7ae54a19b8549a1cd69f6f06ab58bbfc7cbf88f3bfe`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs54h -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 先看 `backtrace.c` 断言是否消失；若 `pgz_protect` 仍 panic，下一步把
  `IOFramebuffer` 留空（只发几何）再试，避免 IOKit 进入真正 framebuffer 路径；
- audit 的 `IOFramebuffer` 应显示 `0`；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
