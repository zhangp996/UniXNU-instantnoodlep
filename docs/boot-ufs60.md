# boot-ufs60：修 kona_draw_apple 边界/指针，黑底白色苹果上屏

ufs59 的 swap 线程已启动，但 logo 绘制越界 panic：`pc/lr` 在 kona display
代码，x20=0xff000000（黑），说明画帧时指针/边界出错。ufs60 把每个像素写入
都收进 `kona_put_pixel()` 并做完整校验。

## 1. 边界与指针

- `kona_put_pixel()`：
  - `x in [0,1080)`、`y in [0,2376)`；
  - `offset = (unsigned long)y * 4320 + (unsigned long)x * 4`；
  - `offset + 4 <= 10264320`；
  - `*(volatile uint32_t *)(dst + offset) = color`（BGRA）；
- 清屏、身体椭圆、咬口、叶子、果柄全部走同一个 `kona_put_pixel`；
- 几何用 **signed int** 坐标；椭圆/叶子判定用 **64-bit** 乘积，避免 32-bit 溢出；
- 每 tick 先清黑再画，清屏同样走边界检查；
- 映射改为 **精确 10264320 字节** + `kIODirectionOut`（原来 `kIODirectionNone`），
  确保映射可写；swap 线程日志增加 `stride=4320`；
- 绘制参数打印一次：
  `kona display: apple draw cx=… cy=… rx=… ry=… bounds=(…,…)-(…,…)`。

## 2. 保留

swap 计数/日志、/vram、原厂槽 285/320/332、applyStateRequest surface、
IOFramebuffer=0、IOFB 几何、isMainDisplay、registerService、
IOUserClientClass、8 核 SMP、安全闸。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs60.img`** | **`b7b937efca8496968fb1dc1b44b7fda3`** | `330247cea094550fd78483d3fd5e47934fc167d6d2ebdeaf90c8120bc2dfd4e1` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `7a1f7d31e73707d13a59f9d8bc1c1456` | `3c6faedf12cd90738462c021b96944a825dea10872e64d7b4e79c0c9b8507fb6` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `914db8c7bb8575cde4924b2e8fed45c9` | `21a3f53a67dab51bb8ac9dd0369d2a145747b4d799f0d680cf75cbc9f49d1348` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`eddd8c69c6f7a4a03cc5cee7d4ce3dc84aa0d7558a4a689ddeba45385a8c33c9`；ADT sha256：
`7c7e71214464a56abda7629c318162d988a65dc261a128270a52c74a806dae64`；显示 archive sha256：`2ae01a3cedc0c1d8e92112c58701b9b7ab3f9002d18c192d73af7074c8ccd259`；probe 源 sha256：
`48f9f88cff9a12b95f8eeee6d3908a8841e9cf23181f15851c7f48d1d826e92a`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff build-tag=ufs60 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- swap n 持续增长，屏幕黑底白色苹果，300 秒无 panic；
- 若仍有写 fault，下一步用 `kIOMapWriteCombineCache` / startHardware 的
  provider 映射；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
