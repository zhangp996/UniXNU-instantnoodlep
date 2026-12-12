# boot-ufs91：纯官方配方对照（关掉自定义显示逻辑）

ufs90 的 XPC 解析仍不可信。ufs91 换成对照验证：用 `kona-custom=0` 关掉
我们自己的 probe/audit、swap、gc、deferred、completion、client 拦截、
symbolizer，看 backboardd/SpringBoard 是否仍卡。未刷机。

## 1. 关掉什么

`kona-custom=0`：

- `kona_bring_up` 仍创建/attach/start/register（板级发布保留），但跳过：
  - `vc_progress_set`；
  - `kona_query_user_client`；
  - deferred swap 启动（并强制 `kona_swap_started=1`、delay 巨大）；
  - `gc_enable(FALSE)`；
  - 静态 TEST FRAME（swap 线程不启动）；
  - 自定义 completion（builder 覆盖已移除，回到 iOS 原 stub）；
- `native_legacy_client_enter/observed` 直接返回，无 client 拦截；
- `kona-exec-sym=0`，不做符号化。

## 2. 保留

- 官方 `CONFIG_XNU_NATIVE_LEGACY_DISPLAY=y` + `libNativeLegacyDisplay.late.a`；
- 板级接入：ADT `/vram`、GOP `0x9C000000`、
  `offline-legacy-register=1 gop=1 pm=1 phase=4 unit-scale=2`；
- 8 核 SMP、`/vram`、其余系统补丁；
- 为发布显示仍传 `kona-legacy-start=1 kona-legacy-register=1`；
- `-v` 保留；不关 gc。

## 3. 目的

验证"我们自己的 probe/swap 代码是否才是挡住 backboardd 的原因"：

- 纯官方配方仍崩 FBSDisplayMonitor → 问题在系统层；
- 能过/出现 iOS 自己的内容 → 我们的 swap/probe  implicated。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs91.img`** | **`641b96d227ede37375368828dc3521bc`** | `a026d7c13de17e568d818137912be974f0287e085f06a05dc08fc5662f99ba63` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `7b809d70be82c61ded2e75a11868780f` | `8fd8c70af0c4eb526ad4af20700ae5d284c1d1d49df0fab007cbbeedd00cf4eb` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `ea61926754b1fa6cb150b70ac06d6dfa` | `b7a6255c9e2eec733cb2ebb3d6138a662ba051f43f994e287ba2b35241dfe646` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`b46c0fbfbe37da0c6b00bc09839a02c1599c8a9e258c1d2e6eceb0d4be5a4820`；ADT sha256：
`a7a457266ffc12633d888537258852f2b2e377109ee76895e7c4be77da488c21`；显示 archive sha256：`fc7c0becad78443a235a0bebbf5e44e6e0026072f164e0ec1fbdd89abd464f2d`；probe 源 sha256：
`9d586d19afb67b970f661cdd068800ae31a080a8523921c2b0a33f3a86e69a22`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 smp=1 cpumask=0xff kona-completion=0 kona-exec-sym=0 build-tag=ufs91 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 纯官方配方下 SpringBoard 是否仍崩 FBSDisplayMonitor+0x488；
- 屏幕是否出现 iOS 自己的内容（logo/进度条）；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
