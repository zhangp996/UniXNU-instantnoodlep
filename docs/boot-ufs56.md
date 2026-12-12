# boot-ufs56：按官方生命周期 start → registerService，出 ufs55 pc=0

官方 `/drivers/xnu-drivers` 生命周期：Match `probe()` → Start `start()` →
Publish `registerService()`；`start()` 成功路径应当发布服务。ufs55 里
`start(original path)=1` 后因 `kona-legacy-register=0` 停在 "started but not
published"，随后 `kona audit: end` 之后出现 pc=0。ufs56 按官方顺序改。

## 1. ufs55 pc=0 离线帧链

| 地址 | 符号 |
| --- | --- |
| `fffffff007a039cc` | `panic_with_thread_kernel_state` |
| `fffffff0074113c0` | `sleh_synchronous` |
| `fffffff0074105a4` | `fleh_synchronous` |
| `fffffff0076d3334` | `bsdinit_task` |
| `fffffff007269c4` | unbacked / 坏 unwind 帧 |
| `fffffff00727805c` | `ast_taken_user` |
| `fffffff0074109c0` | `user_take_ast` |
| `fffffff0074107fc` | `thread_bootstrap_return` |
| `fffffff0074164a0` | `Call_continuation` |

- `x6=0x0a646e65203a7469` 是 little-endian `"it: end\n"`，即
  `iokit/Kernel/KonaDisplayAudit.cpp` 的 `"kona audit: end\n"`；
- `kona_display_audit()` 是 `kona_display_probe()` 的**最后一个调用**；panic
  紧跟在 audit end 日志之后，位于 audit 返回/bsdinit 路径；
- `x8=x9=0x68e6dd879e440085` 非 canonical，像未初始化/PAC 化的函数指针；
  `pc=0/lr=0` 是 br/blr 到 NULL；
- 对象已 `start()` 但未 `registerService()`，违反官方生命周期；IOKit/IOFit
  在未发布对象上走到 null 指针。

## 2. ufs56 改动

- start 成功后**强制立即 `registerService()`**；`kona-legacy-register` 只作
  诊断（默认 1，即使传 0 也按官方顺序发布），只有 start 失败才跳过并打印；
- register 前后打印：
  - registry path（`getPath(..., gIOServicePlane)`）；
  - `getState()` 与 `kIOServiceRegisteredState` 位、`isInactive()`；
  - `IOFramebuffer`/`IOFBWidth`/`IOFBHeight`/`IOFBRowBytes`/`IOFBSize` 数值；
  - `isMainDisplay`；
- start 失败路径保持只打印、不 release/stop/register，不 panic；
- 其余不变：ADT `/vram`、原厂槽 285/320/332、`applyStateRequest` 传
  `+0x13c8` surface、`IOFramebuffer=0`、vtable 扫描/零槽 guard、backtrace
  sentinel、8 核 SMP（`smp=1 cpumask=0xff`）。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs56.img`** | **`340ba0a6317d6e13dc2c96b2c4c9aed0`** | `c340773a70deb955572d2691f0230e02772b2d98d6ce1b06cba801efd237c09d` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `cd644b460d61829e2919a462d121c8d9` | `7f9ccf55108c53a4702bf15e341d500fb28a1e3273878db8dfc03079b7acbcd4` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `9896d550d9c71035243ed7c6e1983670` | `36767d9b66a8139c9ab95dca81e9eabadb2067c2f4b9abfeaa89118e9f1b5b1f` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`e38108517ef247dc9b87195b7a220759196435a0ddf8c4636fa6be8bfde92d11`；ADT sha256：
`4ca3a3214c8eac5464f02baf330485a7aa181533c86638487ea7b34651d92b4d`；显示 archive sha256：`e5e207557c3191b423cc56bf495623523d1cf74105aa57f8a53a1d296e639c9a`；probe 源 sha256：
`fa71fc6d475570ebd1c436e3143b3bfc3810e01681bbcb6de78553e3b2ffdd75`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff build-tag=ufs56 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- 启动看 `lifecycle start succeeded; registerService`、pre/post-register 的
  path/state 与 `IOFramebuffer=0` 数字；目标是不再 pc=0，并让 backboardd 有
  机会 open；
- 若 register 本身触发问题，pre-register 日志在场，post-register 缺失即定位；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
