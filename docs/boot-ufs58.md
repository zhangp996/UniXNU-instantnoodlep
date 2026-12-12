# boot-ufs58：软件 vsync/present 跑起来，按官方 3 次 swap + 内容变化验收

官方 `/porting/display` 的显示里程碑是 **300 秒内 3 次 swap + Apple logo + 无
panic**，不是 SpringBoard。ufs58 在 start/registerService 之后启动一个
**30 Hz 软件 vsync 线程**，把测试帧写进 GOP scanout 并计数；同时保留 ufs57 的
fbclient/匹配/IOUserClientClass 可观测性。未刷机。

## 1. 软件 present/swap

- 线程启动：`kona display: swap thread start kr=…`；
- 映射：GOP 物理 `0x9c000000`、长度 `0x2300000`，
  `IOMemoryDescriptor::withPhysicalAddress` + `kIOMapInhibitCache`；
- 每 tick（`IOSleep(33)`，约 30 Hz）：
  - 填 1080x2376 渐变；
  - 画白色测试 logo 块（**不是最终 Apple logo**，官方 boot-progress 只画文本）；
  - `kona_swap_count++`；
  - `n<=3` 或每 30 次打印
    `kona display: swap n=… src=… dst=0x9c000000 bytes=…`；
- 判据：日志出现 **≥3 次 swap**，屏幕内容变化（渐变/白块），无 panic。

## 2. 保留

- ufs57 的 `kona fbclient: newUserClient enter/result`（限频 16 次）；
- `serviceMatching("IOMobileFramebuffer")`、`("IOMobileFramebufferLegacy")`、
  `("NativeLegacyDisplay")`、`("IOFramebuffer")` 自检，打印 present/absent、
  class、path；
- `IOClass`/`IOUserClientClass` 打印；缺失时补
  `IOMobileFramebufferUserClient`；
- /vram、原厂槽 285/320/332、applyStateRequest surface、IOFramebuffer=0、
  IOFB 几何、registerService、8 核 SMP、安全闸。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs58.img`** | **`c4c20d3f40cc12a236eeb1269ed016b6`** | `275eacbc966813f8d8207b4e7c7c7f76210704f5a71c4205a3a65d81bca3e3b3` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `cf75846dc11361af52364d37f3c7f0d4` | `1432fb831cf09d4e02f3cf09ded470e8e0b214a2db744f3e7d8ffe45c8abcc7d` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `8cd4540e04d79c390e069887904f293f` | `8547ee04eda1cc9a1277ba4c1205653222f4fcb2a2ee7d6535c7112053f2be35` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`a4cf6ce4dd0038a066f4696f8f9d2e05c82d4d749c89d37ebeeac7ea575c157b`；ADT sha256：
`f29d5ef05471abf10ad66973215999e8fd062425e58d5a3cd8c9300e4ae46f8f`；显示 archive sha256：`0f49f4bb44872fa4e1e73e309d72616297ba5220b1a640d065a868e10c1dfc10`；probe 源 sha256：
`cc2cd3645a0934306c299e645d05cd0bc09bdf5ff6e60782bae0d99052fb2c91`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff build-tag=ufs58 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 边界

- 本轮只本地构建，**未刷机**，`hardware_tested=false`；
- 测试帧不是最终 Apple logo；若 3 次 swap/内容变化成立，下一步再接官方
  boot logo/present 资源；
- 若 swap 线程报 `has no GOP mapping`，说明 scanout 映射失败，需要复用
  startHardware 的 provider 映射。
