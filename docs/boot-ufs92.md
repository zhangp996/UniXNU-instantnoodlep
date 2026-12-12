# boot-ufs92：内核只读 dump SystemOS backboardd

ufs91 证明问题在系统层。ufs92 只加 `kona-bbdump`：内核只读读取
`/usr/libexec/backboardd`，经串口按 64 字节 hex 导出，主机解析 Mach-O。
显示/稳定行为不变（ufs91 官方对照）。未刷机。

## 1. 实现

- `kona_bbdump_start()` 在 `native_legacy_display_late_probe`（SystemOS/Data
  mount 后）调用；
- 解析 `kona-bbdump`（默认 0 完全跳过）与 `kona-bbdump-off=<n>`；
- 内核线程只读打开 `/usr/libexec/backboardd`：
  - 失败时打印并尝试 `/System/Library/CoreServices/backboardd`、
    `/usr/libexec/backboardd`；
  - `vnode_getattr` 取 size；
  - 64 字节一块 `vn_rdwr` 读，静态块/行缓冲；
  - 每行 `kona bbdump: off=0x… <128 hex>`，`IOSleep(2)`；
  - 末尾 `kona bbdump: end path=… size=0x… crc=0x…`。

## 2. 已知限制

- 本内核构建未导出 `VOP_READDIR` 宏，目录 readdir 暂以
  `kona bbdump: readdir skipped (use path fallbacks)` 记录；路径回退仍执行。
  下一步用 `vnode_readdir64` 包装补上。

## 3. 保留

- ufs91 官方对照：`kona-custom=0`、官方 native legacy display archive、
  ADT `/vram`、GOP `0x9C000000`、`offline-legacy-*`、8 核 SMP、`-v`；
- 不改任何显示/稳定补丁。

## 4. 抓取

- 主机 115200 串口抓取；
- 从 `kona bbdump: begin path=/usr/libexec/backboardd size=0x…` 开始，
  到 `kona bbdump: end … crc=…` 结束；
- 中断后用 `kona-bbdump-off=<已收到的字节偏移>` 重试。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs92.img`** | **`a2265b0fba4d7a5031b9660b6a75d5f6`** | `9dc3b135378a1267b6713c704f635dda49eb4d68c4228c4f0fc85406769b68af` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `a7f3df578a262b6bdc8fb6abf7e94f74` | `f553789f6327ea2cb0b9e1732e228bdc8e486724f7bb7e39c7043eb2662d78c6` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `4e5b9af144fd8a3510b550b098aa06e3` | `5bb7e824b9909a6b004e9019a72c22058491590d5dfece231c9702ed66cf2cca` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`1baea7248404ed38883c0e10a17f959198dbdbcb8e8bc9bb308c6a30e89deb42`；ADT sha256：
`450aaaeb238a99231caf175630c854636044f151f0a65807be5a5ca021c4609b`；显示 archive sha256：`15378d283daefcb73f8cd8b01e9ccc0df1890b66f20cb355b719c71a0dc59126`；probe 源 sha256：
`9dc87c288ff4c40c0f7eb55b1d27ef7b3e5f916e84ab0222faab91d65c8c4b45`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-bbdump=1 kona-bbdump-off=0 smp=1 cpumask=0xff kona-completion=0 kona-exec-sym=0 build-tag=ufs92 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- 串口出现 `kona bbdump: begin … size=…` 与完整 hex/end crc；
- 主机还原 Mach-O 后反汇编 `IOServiceMatching`/属性键/显示枚举入口；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
