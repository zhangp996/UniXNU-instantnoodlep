# boot-ufs53y：恢复槽 285 为原厂 family 实现，不再自己建 default surface

官方 /porting/display 明确：`create_default_fb_surface` 是 family 自己的槽（void），
24A446 adapter 通过原厂 IOSurfaceRoot factory 提供 default surface、校验后再把
ownership 转给 display family；返回值寄存器不是对象指针。官方参考 probe 只创建
provider nub（plain IOService + IODeviceMemory）、attach 到 resource service、
start，然后 `display->start(nub)`；surface 是**基类自己的槽 285 原厂实现
0x4e4ea10** 在 start 里完成的。我们之前用自己的实现覆盖槽 285，是
ufs53t/u/w 一系列 panic 的来源。ufs53y 恢复原厂槽 285。未刷机。

## 1. 恢复内容

- 类声明不再有 `void create_default_fb_surface() override;`；改为非虚的
  `native_legacy_custom_surface()`（保留代码但不进 vtable）；
- 最终 kernel `__ZTV19NativeLegacyDisplay` 槽 285 =
  **`0xfffffff004e4ea10`**（family 原厂实现），不是我们的函数；
- pre-start helper 只做：
  - 填平台字段：`+0x1458` width、`+0x145c` height、`+0x14a0` config
    （format 0x42475241、bpe 4、gate、plane format）、`+0x1520` bit0；
  - 发布 property-only `vram`/`PurpleGfxMem` 服务（reg/base/size，
    memcount=0，不映射）；
  - 只读打印 `fromPath("/vram")`、表 count/name/alias/size/installer、
    `0x4c90468(root,"PurpleGfxMem")` lookup；
  - **不创建 surface、不调 factory、不调 installer、不写表**；
- probe 调 pre-start 后返回 1，照常 `attach`/`start`；原厂
  `IOMobileFramebufferLegacy::start()` 自己走槽 285（factory 等）；
- start 后打印 `+0x13c8`、start 返回值、isMainDisplay、registry 实例；
- 安全闸保留：pre-start 拿不到 root 时仍跳过 start；start 失败只打印/保留，
  不 panic。

## 2. 预期日志 / 验收

```
kona legacy-display: pre-start platform fields w=1080 h=2376 fmt=0x42475241 gate=1
kona legacy-display: pre-start fromPath /vram DT=0x... path=... class=IOPlatformDevice name=vram
kona legacy-display: pre-start table count=1 name=0x410f7ea alias=0x410f7ef size=0x400 installer=...
kona legacy-display: pre-start lookup PurpleGfxMem -> 0x...
kona legacy-display: default-surface prepared=1
kona legacy-display: base create_default_fb_surface will run in family start; no manual surface
kona legacy-display: attach(disp0)=1
kona legacy-display: start(original path, disp0)=1
kona legacy-display: post-start default-surface +0x13c8=0x...
kona legacy-display: isMainDisplay=...
kona legacy-display: registerService ...
kona legacy-display: publish path done ...
```

关键判据：`+0x13c8` 非 0、`start=1`、registry 出现实例。若基类 start 失败，
只打印，不 panic；不会再有我们自定义 factory/dict 的 panic。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53y.img`** | **`de6ee071806ec1e65e08cd01e728e341`** | `df7073c74d9bbf467ddffc03c38c2918f24dab8d53086ad76ce76c0369791520` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `f22388fabb6cd1e4c1b6004097b17680` | `8978a728cd4c9c3d66beb2f07ec20d4aa02fbbfdee0bc021ef00528a6e7b8225` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `f10d0f19c41587184b84a22c9d196c49` | `a239d61341bde7a4798bd65a6436ad33d8f449cf93c9acbc3a18098edfadc29a` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`daca3ab4211757cf3f9707a65dd598324c826340bc7075f1a30790c73fc8f12d`；ADT sha256：
`69c4ffd98b0da51c362dcdc3082e7809ea3adf788837d8d3dad0e4b3ad765fe8`；显示 archive sha256：`e587b651bf98ecec490e3cf333f04e94a5dd92cd9099e55c098f7318f69f1592`；probe 源 sha256：
`22db8d703d43d96ac045c78588d9d5ca326c6823ecfd06cd964a5d6af44c1dd8`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`0ccc789849fac9be01257c2ed7157a5abaaa58b756e60bd05d2812fbac243f06`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53y -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 保留项

- 安全闸保留（pre-start 无 root 时跳过 start；start 失败只打印）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots；ADT 根 `/vram` 保留。

## 5. 改动文件

- `scripts/build-gop-legacy-display.py`：
  - 去掉 `create_default_fb_surface` override 注入并重命名自定义方法；
  - pre-start 只填平台字段/发布服务/只读诊断，返回 1；
- `scripts/LegacyDisplayProbe.cpp`：start 后打印 `+0x13c8`；
- `docs/boot-ufs53y/`：header、bindings、编译副本、build-report.json、
  slot285-evidence.txt；
- `docs/boot-ufs53y.md`、`docs/boot-ufs53y.json`；
- payload：`build-tag=ufs53y`。

## 6. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- 原厂槽 285 是否成功取决于平台字段/service/表；若 start 失败，日志只打印，
  不 panic。
