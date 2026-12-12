# boot-ufs62：gc_enable(FALSE) 停内核文本 + 静态干净帧 + FB OPEN 计数

官方机制：`gc_enable(FALSE)` 会 `disableConsoleOutput=TRUE`（非 serial 时）并
关 vc 字体；内核屏幕诊断/进度页本身就是文本覆盖层，不是 iOS logo/进度条。
ufs62 用官方 `gc_enable(FALSE)` 停刷屏，换成静态干净帧。未刷机。

## 1. gc_enable(FALSE)

- `gc_enable()` 在 `osfmk/console/video_console.c` 是 **static**（`nm`:
  `s _gc_enable`），不能从 probe 直接调；
- ufs62 在同一文件加导出包装：
  ```
  void vc_disable_output(void) { gc_enable(FALSE); }
  ```
  `nm` 确认 `_vc_disable_output` 存在；
- probe 在 swap 线程启动并打印 n=1..3 后：
  `IOSleep(120); IOLog("kona display: gc_enable(FALSE) called"); vc_disable_output();`
- `gc_enable(FALSE)` 非 serial 时置 `disableConsoleOutput=TRUE`，同时
  `gc_ops.enable(FALSE)`（vc 字体关）；
- panic 走 `gop_console_panic()` 直接 GOP painter，不受影响。

## 2. 静态干净帧

`kona_draw_static_frame()`：

- 黑底；
- `UNIXNU DISPLAY OK 1080X2376`，5x7 字模 scale 3，位置 (288,1080)；
- `FB OPEN <n>`，位置 (459,1180)，n=`kona_client_opens`
  （newUserClient enter/result 各加一次）；
- 不再有动画进度条/苹果形状；线程每 tick 重画同一静态帧，gc 后的下一帧会
  把残留文本清掉。

## 3. backboardd / FrontBoard

- `serviceMatching` 自检与 `kona fbclient` 在 gc 之前打印；
- gc 之后控制台可能被抑制（serial 仍可输出时保留）；
- **屏幕上的 `FB OPEN n`** 是 gc 之后的 backboardd open 指示：若 n 仍 0，
  说明 backboardd 仍未 open；结合 gc 前 `IOMobileFramebuffer`/`IOFramebuffer`
  匹配结果，可判断类名/match category 是否是最后一环；
- FrontBoard `FBSDisplayMonitor+0x488` 仍很可能是 backboardd 未发布 display
  的结果。

## 4. 保留

/vram、原厂槽 285/320/332、applyStateRequest surface、IOFramebuffer=0、
IOFB 几何、isMainDisplay、registerService、IOUserClientClass、swap 线程、
8 核 SMP、安全闸。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs62.img`** | **`31439815dc724f7606befbbe51214bd4`** | `732435fbf4f8d4965831da606e8a0de54ff5c8e3e7ff8ac5736f3886f64aafeb` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `c277150a837096d7c13ec012f013db44` | `5d472dcc69af579089f4b54ac69d50b8cb390f707137a6fbbccbd391372d45e3` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `3a0b036aaabb025fbdfe6226c64061b2` | `cc740af4d620dbada1db0a03623040cb4c28c6b1052e7df1bb2a1f15a4bbb60d` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`b1f85ead835b5fcade21b18280fa58f6527d0ae188f9abf0d70d8f8cc8353395`；ADT sha256：
`df157b907a0dc54e1217bacc60c67be516f9004df442d533de95b02b8649c6df`；显示 archive sha256：`b50bd60c9a417615b6dd83109a177844d9c618b8dc7e6e5258c3a7d5f63d74bb`；probe 源 sha256：
`f2ad150decf64aec8fbcc03575c29ce32345ec4de2796052a32d039033227a87`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff build-tag=ufs62 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- 屏幕只有 `UNIXNU DISPLAY OK 1080X2376` + `FB OPEN n`，无内核文本滚动；
- swap 持续、无 panic；
- 若 `FB OPEN` 仍 0，backboardd 仍未 open；下一步按类名/match category
  让 `IOMobileFramebuffer` 匹配到我们；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
