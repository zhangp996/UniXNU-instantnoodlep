# boot-ufs75：pendingSwapTime 完成时间 + words[0]

ufs74 保持稳定（IOFramebuffer=OSNumber 0 + VBL）。ufs75 按官方
LLM-Docs 补 pendingSwapTime：提交时记录 `mach_absolute_time()`，完成时把
`SwapInfo::words[0]` 写成完成时间（非 0/非旧值），并打印每次 swap 的
`words[0]`。未刷机。

## 1. 实现

- swap 线程每 tick：
  1. `pending = mach_absolute_time()`（提交）；
  2. 画静态帧；
  3. `done = mach_absolute_time()`，`done==0` 时置 1；
  4. `display+0x108 = done`（`words[0]`），`+0x110 = pending`；
  5. 打印：
     `kona display: swapinfo n=… words0=0x… pending=0x… (+0x110)=0x…`；
- 同时保留：
  `kona display: vbl n=… t=0x… (+0x108)=0x… (+0x110)=0x…`；
- `words[0]` 每次递增，保证非 0、非旧值。

## 2. 驱动侧限制（重要）

`NativeLegacyDisplay.cpp` 的官方 `SwapInfo` 块在本树里是 **macOS 条件编译**：
生成源里能替换 `info.words[0]`，但编译对象里没有 `swapinfo` 字符串，说明
该块没有进入 iOS 构建。因此 ufs75 在 **probe** 里按 legacy 布局
（+0x108/+0x110）写/打印 `words[0]`。如果 userland 读的是 family 私有
SwapInfo ring，下一步需要把该块移出 macOS guard 并在 iOS 路径编译。

## 3. 观察

- `words[0]` 递增，`sel=3/4/5/6` 是否出现；
- `comm=backboardd` 的 OPEN、FB OPEN 是否增长；
- 若仍无，下一步是 family 私有 SwapInfo ring 的 iOS 编译路径。

## 4. 保留

IOFramebuffer=OSNumber 0、IOFB 几何、isMainDisplay、registerService、
user client 拦截、swap、gc、/vram、8 核 SMP、安全闸、HID/端口/caller/
bootstrap 诊断。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs75.img`** | **`8d190fdf01db5a83db39fe16d0970fce`** | `4e0a4bb2a77254c3e8ffea4095e3b762110cbb93ce9e4e92a9b181aadb302fc1` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `42ec915a8c35d519a6575c5e199eae58` | `2850e4d0600b7416da2a46085684d85d74c7ccb81f2020f8a84c7c678b4f7083` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `cb02478e5fc6552ef46099c59f1e9008` | `01c39cc6c5dc03576e91e52b0ce3f9395b9eff922a6838abc2c6df59696827dd` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`fb331b3e118d25f6bc37a88fccf9c1cc742d6cd5a143dac26ff5bfc6f42d733b`；ADT sha256：
`305583cb8ee67b8ef792462424a1ae086fb3bb62d5acdf5c2c5ce4780ffa3ae3`；显示 archive sha256：`e81eaff787ab204403f4be4f58d7a7aa140ce37efe2c95524087c369a826385c`；probe 源 sha256：
`29b203bdd3954811daf2c75a00f706bdf6cc43bd9833b88f5e5bbe98ed09d367`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`e6d3d60c8763aa4ec8bdb2cc8b145422d9ce73942e48dbc0c96acf67f261946a`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 build-tag=ufs75 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- `words[0]` 每次递增、非 0；
- 出现 `sel=3/4/5/6` 或 `comm=backboardd` 的 OPEN 即说明 pending/VBL 补齐；
- 若仍无，family 私有 SwapInfo ring 的 iOS 编译路径是下一个缺口；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
