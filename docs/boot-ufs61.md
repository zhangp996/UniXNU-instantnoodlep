# boot-ufs61：停 vc 覆盖，换中性 TEST FRAME，回到 backboardd/FrontBoard

官方 `/porting/display` 的 Apple logo 是 **iOS 用户态**画的；内核
`boot-progress`/vc 只画文本。ufs59/60 的手绘苹果是测试帧，ufs61 已移除。
未刷机。

## 1. 停 vc 覆盖

- display start/register 之后调用官方 `vc_progress_set(FALSE, 0)`，停掉 vc
  progress 覆盖；
- `vc_enable_progressmeter` 在本内核链接里未导出（undefined symbol），所以只用
  `vc_progress_set`；
- panic 屏幕走 `gop_console_panic()`（直接 GOP painter），不受 vc progress
  状态影响，保留 panic 输出；
- 日志：`kona display: vc progressmeter stopped; panic still uses gop_console_panic`。

## 2. 中性 TEST FRAME

`kona_draw_test_frame()`：

- 黑底；
- 中央白色 600x80 进度条，位置 (240,1300)，4 px 白边，填充量 `n % 100`；
- 上方 5x7 字模 `TEST FRAME`（scale 4，位置 420,1150）；
- 明确不是 Apple logo；swap 计数/日志继续。

## 3. backboardd/FrontBoard

保留：

- `kona fbclient: newUserClient enter/result`（限频）；
- `serviceMatching("IOMobileFramebuffer"/"IOMobileFramebufferLegacy"/
  "NativeLegacyDisplay"/"IOFramebuffer")` 自检，打印 present/absent、class、path；
- `IOClass`/`IOUserClientClass` 打印；缺时补
  `IOMobileFramebufferUserClient`。

如果 `IOMobileFramebuffer`/`IOFramebuffer` 匹配仍 absent，说明 backboardd
看不到我们的 `NativeLegacyDisplay` 服务（类名/match category 不匹配），这是
主线下一步，不是内核帧的问题；FrontBoard `FBSDisplayMonitor+0x488` 很可能
是 backboardd 未发布 display 的结果。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs61.img`** | **`2159bdaceab8236ec2d75f5f1c27220d`** | `33c8198370f9f6162828572adc66426bd21941dc51e96f09848c91cb59acec06` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `c78adbb8738866672622d3a3ae06c4c2` | `3e98fa4f9fcc4e52fb58f9f02b75ad1b3350b2825f1e9647fa3779c41b752113` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `37e1cc6bde2986c0eb1397d862ccc7ed` | `032bd2c7be54a704e00b5d3c7476e56ca5a34d99fdcadb068fa3e84f6471180a` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`441fb1b34da920ff4076707363ef69da8a1751a751772df5674a781bab5a7439`；ADT sha256：
`326def7d97506aa9d0b3eafaa40cb2c3a1a3b7d12df433a1050cdf0fff8408d1`；显示 archive sha256：`278ef3fe2a1190deaee0a7fc0209573fb48d8fbc756ba5ec3fca2c2874012a14`；probe 源 sha256：
`26ae04353d8592160e3d716af0134f4e7a3d69428ae2a24433aa3a1da72bbdeb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff build-tag=ufs61 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 屏幕稳定显示 TEST FRAME，不再被内核 progress 覆盖；swap 持续、无 panic；
- 若 vc 文本行仍偶尔出现，下一步在 start 后导出/调用 `vc_enable(FALSE)`
  （panic 已由 gop_console_panic 独立绘制）；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
