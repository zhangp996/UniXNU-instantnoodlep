# boot-ufs59：官方 boot progress 真 Apple logo + backboardd 检查

ufs58 已确认渐变+白块上屏、swap n=1..3、无 panic。ufs59 把测试帧换成
**黑底 + 白色 Apple logo**（手绘形状，未找到可用的 IPSW boot-logo 位图资源，
报告标注来源），30 Hz 继续 present/swap 并计数；保留 ufs57/58 的 backboardd
可观测性。未刷机。

## 1. Apple logo

`kona_draw_apple()` 每 tick 画 1080x2376：

- 黑底；
- 白色苹果身体：椭圆中心 (540,1228)，rx=270、ry=310；
- 右侧咬口：黑色圆 (745,1078)，r=125；
- 白色叶子：剪切椭圆 (625,838)，105x38；
- 白色果柄：叶与身体之间的小矩形。

来源：工作区/IPSW 解包没有现成的 boot-logo 位图，因此是**手绘白色苹果
silhouette**，不是 Apple 位图资源。官方 `zzz-boot-progress` 仍在（画文本），
但 30 Hz swap 线程每 tick 重画 logo，屏幕最终显示 logo。

## 2. swap 与 backboardd

- `kona display: swap n=…`（n<=3 或每 30 次），映射 GOP
  `0x9c000000/0x2300000`，`IOSleep(33)`；
- `kona fbclient: newUserClient enter/result`（限频 16 次）；
- `serviceMatching("IOMobileFramebuffer"/"IOMobileFramebufferLegacy"/
  "NativeLegacyDisplay"/"IOFramebuffer")` 自检，打印 present/absent、class、path；
- `IOClass`/`IOUserClientClass` 打印；缺失时补
  `IOMobileFramebufferUserClient`。

## 3. 保留

/vram、原厂槽 285/320/332、applyStateRequest surface、IOFramebuffer=0、
IOFB 几何、isMainDisplay、registerService、8 核 SMP、安全闸。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs59.img`** | **`f04898f6cae0505687380cb760eedc6f`** | `34f677a8e375c0916a1dd1b680db0541aba5f0e51038d41dd7a23abdbedf629e` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `39df0087c98d323497a88c60dbb908d2` | `6ba6d14fc10904a7d4e816f21330ad7c00b8241e11010dd87b50038fa36cc8b9` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `0d386e94e971305dcf8c6824cbd6f4d8` | `4e5e22513ad2eeb47ac44414f77ba5a606f2ec5f6ffe1ec8aa8b0b6ec4468734` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`244070fee7907d7daab71874c2ac0c00cac08a9ab628e43a04f7b3ace6cfc0da`；ADT sha256：
`642b6738724095c0ef6a5321c03c04f6bbb9ba383f94416be02ca18fd3d38f53`；显示 archive sha256：`c7cf80fb423da221551b477fec9abf696012ee221d113ee761980611d845e66b`；probe 源 sha256：
`bb25e253a5bed534d1a17eebd49892db9eea2e5ae0e0e3a0aaeb70be14885209`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff build-tag=ufs59 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 屏幕出现黑底白色 Apple logo（手绘）；swap 持续计数；300 秒无 panic；
- `kona fbclient` 若出现，说明 backboardd 来开；若仍无，看匹配自检的
  present/absent 与 IOUserClientClass；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
