# boot-ufs80：swap 线程推迟到 boot 之后，移除 VBL/completion

ufs78 日志显示 swap 跑到 4140、但 `Doing boot task`/`check_np OK`/`exec` 全为 0，
即没进用户态。ufs80 把 swap 线程推迟到 boot 后，并移除 VBL/时间/completion
改动，先恢复用户态。未刷机。

## 1. swap 线程延迟

- display probe 不再启动 30 Hz 线程；
- 解析 `kona-swap-start`（默认 20 秒），打印一次
  `kona display: swap thread deferred until t=… (kona-swap-start)`；
- 1 Hz `kona_sc_watchdog` 在 `kona_sc_ticks >= delay` 时调用
  `kona_start_swap_thread()`；
- 线程启动后只画静态 TEST FRAME、计数打印。

## 2. 移除 VBL/completion

- builder 不再 patch `pendingSwapTime`/`SwapInfo`/`collectCompletionReports`；
- iOS 源 stub 恢复：`count=0`、返回 `kIOReturnUnsupported`；
- swap 线程不再打印/触碰 `swapinfo`/`completion`；
- 保留 ufs62/71 稳定集合：
  `/vram`、IOFB 几何、isMainDisplay、registerService、user client 拦截、
  gc_enable(FALSE)、静态 TEST FRAME、8 核 SMP、安全闸、诊断。

## 3. boot 阶段顺序证据

应重新出现：
- `SystemOS mount`
- `kona data: mount`
- `load_init_program`
- 首次 `check_np OK`
- 首次 `Doing boot task`

swap 延迟后，probe 不再在 load_init_program 阶段跑 30 Hz 线程。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs80.img`** | **`ae39f7e5853bbd2c567a9a0d30aaee55`** | `d9e52a471df4070c12602c5546a1c7dcc41e191199f239aaa8c11550e5d47f91` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `952ecbacd8ded6ad5cce5969226af84d` | `a0e874bc9dbfa9257bb1e02bdb639814a4fb71cf1000f47a7d08b411616893ad` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `f90b695cdd34feea473c869cfd8dcdad` | `c73aa5052c9432b196903116d296f614ac2a86213e8ee6fc5d472bdb4734a038` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`0b45548a1cd4c4b526e58e06805123ff14145a4d887a889a6dcaf17833180886`；ADT sha256：
`efdc46198783515366cfe11f19f689d90ea2076607a7128afd6b7a0c08326771`；显示 archive sha256：`0a12b3e905335e5e3b8e0c90b49eb375d398cebe766fa2ff54d6e07675971281`；probe 源 sha256：
`9208dffa4701c51206084cf7ef533c5358bbf51e0e6ce1dd919c69d9b6001127`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-swap-start=20 build-tag=ufs80 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 日志重新出现 `check_np OK` 和 `Doing boot task`（用户态恢复）；
- swap 在 t>=20 后启动，屏幕 TEST FRAME 仍出现；
- 若用户态恢复，下一步再把 completion/SwapInfo 作为 =1 路径加回；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
