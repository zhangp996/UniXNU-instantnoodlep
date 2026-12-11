# boot-ufs53e：`start_hardware` 的真实槽是 274（不是 337），补 GOP 后端

ufs53d 实机已无 panic，start 走到原厂失败日志：

```
kona legacy-display: slot=335 called (stub)
start_hardware failed
kona legacy-display: start(original path, disp0)=0
kona legacy-display: isMainDisplay=0
```

离线用字符串 xref 定位后确认：失败的是**槽 274**，我们此前把
`startHardware` 放在推断槽 337 是错的。本轮把 `startHardware` 移到 274，
并给 disp0 补 GOP scanout 的 device memory。

## 1. `start_hardware failed` 的精确来源

- 字符串 `start_hardware failed` VA：`0xfffffff0041a1581`；
- 全 `IOMobileGraphicsFamily.__TEXT_EXEC` 唯一 xref：`0xfffffff004e435f0`
  （位于槽 86 `IOMobileFramebufferLegacy::start`，函数基址
  `0xfffffff004e428cc`，偏移 `+0xd24`）；日志调用
  `0x4e435f4 bl 0x4e42694`（family 内 log helper）。

失败布尔值来自它前面的调用：

```
0xfffffff004e435d0  ldr  x0, [sp, #0x98]      ; this
0xfffffff004e435d4  ldr  x8, [x0]             ; vptr
0xfffffff004e435d8  ldr  x8, [x8, #0x890]     ; 0x890/8 = slot 274  <-- start_hardware
0xfffffff004e435dc  blr  x8
0xfffffff004e435e0  tbnz w0, #0, 0xfffffff004e435fc   ; success
0xfffffff004e435e8  ldr  x0, [sp, #0x98]
0xfffffff004e435ec  adrp x1, ...
0xfffffff004e435f0  add  x1, x1, ...          ; "start_hardware failed"
0xfffffff004e435f4  bl   0xfffffff004e42694   ; log
0xfffffff004e435f8  b    ...                  ; return false
```

原厂槽 274（`0xfffffff004e4de44`）就是“返回 false 的空实现”：

```
0xfffffff004e4de44  sub  sp, sp, #0x10
0xfffffff004e4de48  str  x0, [sp, #8]
0xfffffff004e4de4c  mov  w8, #0
0xfffffff004e4de50  and  w0, w8, #1
0xfffffff004e4de54  add  sp, sp, #0x10
0xfffffff004e4de58  ret
```

所以平台子类（AppleMobileDispH10P）本来要覆盖的正是槽 274；我们把
`startHardware()` 从 337 移到 **274**，槽 337 恢复成 opaque（绑定原厂
`0xfffffff004e5ac80` 的空调方法）。

对象 vtable 实测（ufs53e）：

```
slot 21  -> __ZN25IOMobileFramebufferLegacy4initEP12OSDictionary
slot 188 -> __ZN19NativeLegacyDisplay11getDotPitchEPj
slot 274 -> __ZN19NativeLegacyDisplay13startHardwareEv
slot 320 -> __ZN25IOMobileFramebufferLegacy20getDisplayDimensionsEPjS0_  （内联，读 GOP 尺寸）
slot 335 -> __ZN25IOMobileFramebufferLegacy9opaque335Ev                 （日志桩）
slot 337 -> __ZN25IOMobileFramebufferLegacy9opaque337Ev                 （恢复 opaque）
Legacy 未定义导入 = 156
```

## 2. `startHardware()` 这次会真正成功

官方 `NativeLegacyDisplay::startHardware()` 的判定链：

1. `offline-legacy-gop==1`（我们已传）；
2. `PE_current_console(&video)` 成功且 1080x2376/stride 4320/32bpp；
3. `provider->mapDeviceMemoryWithIndex(0)` 的物理地址/长度与 `video` 一致；
4. `installBootDimensions()` 后 `getDisplayDimensions()` 回读一致；
5. `native_legacy_gop_mapping_observed()` 返回 true。

ufs53e 对 3/4 的补齐：

- **probe 给 disp0 挂 device memory**：`kona_disp0_memory()` 用
  `PE_current_console()` 的实际值建
  `IODeviceMemory::withRange(v_baseAddr, v_rowBytes*v_height)` 并
  `setDeviceMemory()`；日志
  `gop base=0x… w=… h=… stride=… depth=… bytes=…` 与
  `disp0 deviceMemoryCount=…`。本板期望值即
  base `0x9c000000`、1080x2376、stride 4320、32bpp、bytes 10,264,320；
  代码用固件实际值并在日志里逐项打印，若与期望不同可直接看到。
- **8796 尺寸回读**：`installBootDimensions()` 与槽 320
  `getDisplayDimensions()` 都改成 header 内联、共享
  `kona_legacy_gop_width/height`（因为 iOS-17 的 +5808/+5812 字段在
  0x1660 对象里越界）。这样 `startHardware()` 的回读检查通过。
- `native_legacy_gop_mapping_observed()` 现在打印
  `kona legacy-display: startHardware base=0x… w=… h=… stride=…`
  以及 mapping 的 phys/len，并返回 true。

## 3. `create_default_fb_surface`：不是 vtable 槽

- 字符串 `create_default_fb_surface` VA：`0xfffffff0041a2182`；
- 引用点：`0xfffffff004e4ec78` 与 `0xfffffff004e4ecbc`，都在
  **槽 285**（基址 `0xfffffff004e4ea10`，偏移 +0x268/+0x2ac）；
- 这些引用是把它当 `%s` 参数传给 IOMFB 日志，例如
  `0x41a2141` 处的
  `"IOMFB: %s : getMemoryRegion Failed for Surface = 0x%p, sid = %d\n"`
  和 `0x41a219c` 处的
  `"IOMFB: %s : layout_buffers - failed for Surface = 0x%p, sid = %d\n"`；
- 原厂 start 在 start_hardware 成功后调用槽 285：
  `0x4e43604 ldr x8,[vptr,#0x8e8]`（0x8e8/8 = 285）。槽 285 是原厂
  surface/layout 处理函数，**没有单独的 create_default_fb_surface 虚槽**
  需要绑定；本树保持槽 285 为原始绑定。cpp 里真正的默认 surface 安装是
  `NATIVE_LEGACY_DEFAULT_SURFACE` 编译开关（未定义），本轮未打开。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53e.img`** | **`d0703082a9e730cf299cb21d1ed6cbd1`** | `8094ef815699ff39149a18340ea2b7ef2c9c189e111401a5341ec5e8e39c7727` | 139,321,344 |
| `out-ufs52y/…/kernel/kernel.macho` | `e866e78b56733103ccc0f144c39b8f3e` | `95732d0dea36132755ff1e99e7656b1283aef66e735db6b0273ebb2cf692a646` | 56,193,024 |
| `out-ufs52y/…/payload/payload.img` | `34c37bf87817cde0f48b93f429f2a6a6` | `9b0d6ebf7c0e0644a0e3ed4cbaa48bfd486cfac7b3b64bc366268093806ecbc5` | 134,217,728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67,704 |

显示 archive sha256：
`57264834cc29f19723ca107c04fbc5688085a9cb055c621de691f9f4e1ec108f`；
probe 源 sha256：`63c54652…`；payload 内 kernel sha256：`87cd256b…`。

## 5. 上机期望

```
kona legacy-display: commandGate-before-init=0
kona legacy-display: init=1 commandGate-after-init=0x…（非空）
kona legacy-display: kona-legacy-start=1 (present=1)
kona legacy-display: AppleARMIODevice meta=…
kona legacy-display: gop base=0x9c000000 w=1080 h=2376 stride=4320 depth=32 bytes=10264320
kona legacy-display: disp0 deviceMemoryCount=1
kona legacy-display: disp0 published class=AppleARMIODevice name=disp0 path=IOService:/ArmDTPlatform/disp0
kona legacy-display: attach(disp0)=1
virtual bool IOMobileFramebufferLegacy::start(IOService *)
IOMFB: driver commit:
kona legacy-display: slot=335 called (stub)
kona legacy-display: startHardware base=0x9c000000 w=1080 h=2376 stride=4320
kona legacy-display: gop mapping display=… phys=0x9c000000 len=0x9ca800 1080x2376
kona legacy-display: start(original path, disp0)=1
kona legacy-display: isMainDisplay=1
kona legacy-display: registerService returned (void)
kona legacy-display: IORegistry NativeLegacyDisplay present class=NativeLegacyDisplay path=IOService:/…
kona legacy-display: IORegistry IOMobileFramebufferLegacy present …
kona legacy-display: meta NativeLegacyDisplay=… instances=1
```

若 `startHardware` 仍返回 0，新的日志会直接指出缺口：

- `gop console unavailable` / `disp0 deviceMemoryCount=0`：PE 控制台或
  device memory 没挂上；
- 没有 `startHardware base=` 就只有前面的 `gop base=`，说明
  `PE_current_console` 与 disp0 memory 的 base/stride 不一致；
- 若 `deviceMemoryCount=1` 但 start 仍失败，检查
  `mapDeviceMemoryWithIndex(0)` 是否被 AppleARMIODevice 的 DT 路径覆盖
  （此时需要给 disp0 补 `reg`/`assigned-addresses`，属下一轮）。

## 6. 改动文件

- `scripts/build-gop-legacy-display.py`：`startHardware` 337→274（证据注释）；
  槽 337 恢复 opaque；header 内联 `installBootDimensions` /
  `getDisplayDimensions`（槽 320）+ 共享 GOP 尺寸；槽 335 日志桩保留
- `scripts/LegacyDisplayProbe.cpp`：`kona_disp0_memory()`（IODeviceMemory+
  setDeviceMemory）、`gop base=`/`deviceMemoryCount=` 日志、
  `startHardware base=` 日志
- `docs/boot-ufs53e/`：header、original-bindings.S、build-report.json
- `docs/boot-ufs53e.md`、`docs/boot-ufs53e.json`
- payload：`build-tag=ufs53e`，其余参数不变
