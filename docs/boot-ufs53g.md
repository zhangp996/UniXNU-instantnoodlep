# boot-ufs53g：panic 是我们自己写 PE_state（只读 __DATA_CONST），不是 pmap

ufs53f 实机 panic 在 `disp0 alloc` 之后、attach 之前。符号化后 pc/lr
都落在 **probe 自己的 `kona_bring_up`**，不是 pmap/IOSurface：

```
pc 0xfffffff0079d7db0 -> __ZL13kona_bring_upb + 0x6a4
lr 0xfffffff0079d7d80 -> __ZL13kona_bring_upb + 0x674
```

故障指令：

```
0xfffffff0079d7d98  adrp  x10, 0xfffffff007204000
0xfffffff0079d7d9c  add   x10, x10, #0x140      ; x10 = 0xfffffff007204140 = _PE_state
0xfffffff0079d7da0  ldr   x8, [x10, #8]         ; x8 = PE_state.video.v_baseAddr = 0x9c000001 (raw)
0xfffffff0079d7da4  and   x9, x8, #~0xfff       ; x9 = 0x9c000000
0xfffffff0079d7da8  cmp   x9, x8
0xfffffff0079d7dac  b.eq  0xfffffff0079d7dc4
0xfffffff0079d7db0  str   x9, [x10, #8]         ; ← pc：写回 aligned 值
```

`_PE_state` 符号地址 `0xfffffff007204140` 位于内核 **__DATA_CONST**
（`0xfffffff007164000`–`0xfffffff00723c000`）。该段在启动后是只读的，
所以 `str` 触发写保护 fault。`x8=0x9c000001`、`x9=0x9c000000`、
`x19=disp0` 与现场完全吻合；`x28="NXSB"` 只是 APFS magic 残留。

结论：raw `0x9c000001` 不是来自 pmap/IODeviceMemory 的合法性质疑，而是
**我们 ufs53f 加的 `kona_align_console()` 试图改写 PE_state**。这条路径
在 ufs53g 删除。

## 1. 全树 raw 使用点检查

- `scripts/LegacyDisplayProbe.cpp`：
  - `kona_align_console()`（ufs53f 新增）写 `PE_state.video.v_baseAddr`
    → **已删除**；
  - `kona_disp0_memory()` 只把 `raw = PE_current_console().v_baseAddr`
    取一次，`base = raw & ~0xFFF` 后交给 `IODeviceMemory::withRange`，
    并在前一行断言 `(base & 0xFFF)==0`，否则只打印并跳过；
  - `native_legacy_gop_mapping_observed()` 只打印，不传 phys。
- 官方 `NativeLegacyDisplay.cpp` 的 raw 比较：
  - `startHardware()` 的
    `mapping->getPhysicalAddress()==video.v_baseAddr`：本板 video 带
    flag bit，aligned 映射会被判 false，因此 builder 在**编译副本**里改成
    `(mapping->getPhysicalAddress()&~0xfffULL)==(video.v_baseAddr&~0xfffULL)`
    （official checkout 不改，副本 hash 记在 build-report）；
  - 另有 `0x4e...`? 源码第 790/1556/1589 行的
    `video.v_baseAddr!=bootMapping->getPhysicalAddress()` 出现在
    timed-present/fence 路径，本轮不触发；下一轮若用到需要同样 mask。
- `boot_args->Video.v_baseAddr`：本树没有直接使用点（probe 用
  `PE_current_console`，family 用 PE_video）；`PE_state.video` 是唯一来源。

## 2. ufs53g 修正

1. 删除 `kona_align_console()`（不再写 PE_state），panic 根因消除；
2. `kona_disp0_memory()`：
   - 打印 `gop raw=0x… aligned=0x… w/h/stride/depth/bytes`；
   - `base = raw & ~0xFFF`，断言 4K 对齐，否则打印并跳过 withRange；
   - `bytes = stride*height = 4320*2376 = 0x9C9F00`；
3. builder 编译**带 mask 的 cpp 副本**（只改 startHardware 的 phys 比较），
   让 mapped 0x9c000000 与 video raw 0x9c000001 按 4K 帧比较相等；
4. register 仍 deferred（`kona-legacy-register=0`），start 打开
   （`kona-legacy-start=1`）；
5. 槽位保持：init 21、getDotPitch 188、startHardware 274、
   getDisplayDimensions 内联 320、335 日志桩、337 opaque；失败不 panic。

## 3. `offline-legacy-phase=4` / `offline-legacy-pm=1` 官方语义

按本树 UniXNU 官方文档（未猜）：

- `docs/xnu/boot-arguments.md:175`：显示细节行是
  `offline-legacy-gop=1 offline-legacy-phase=<n>`，phase 是显示细节开关；
- `docs/devices/alioth*.md`（多份记录）：
  “GOP presenter (`native_gop_*`) only exists on offline-legacy-phase=3
  and this board runs phase 4, so its counters are zero by construction;
  ... this window server draws into the mapped framebuffer instead.”
  即 **phase=3 才走 GOP presenter，phase=4 是已注册驱动的 mapped
  framebuffer 路径**，不是“跳过原厂 start”；
- `docs/devices/dby-w09.md:321`：官方参考设备的
  `[payload] kernel_args` 保持 `offline-legacy-*` 序列且
  `offline-legacy-phase=4`；
- `offline-legacy-pm` 在官方 cpp 的 `startDisplay()` 里被读取（PMinit/
  joinPMtree/registerPowerDriver 的逻辑电源生命周期开关），与
  “是否调用原厂 start”无关。

结论：**phase=4 不需要改**（它本来就是注册路径的正规值），
`pm=1` 也保持；本轮不更换 phase。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53g.img`** | **`b476009880eaaaefe42478d493e5b399`** | `e8a2633b86a21ae593d1c147b53ec341b737ad23a7fae1a1a8ed35842a2f5b7d` | 139,321,344 |
| `out-ufs52y/…/kernel/kernel.macho` | `9cf0b84e99c10746f717831c99a8c717` | `8a0fe3610779e8a24cbbebf4b140c36851c65d1fdec0187816f429a7ff4216dc` | 56,193,024 |
| `out-ufs52y/…/payload/payload.img` | `f6a2dd8c5ceae77f5d064e314ec26461` | `b8a49650b9e3d864e9042775a36bc93d650f0d35dd3baeb9b762070237a3a5f4` | 134,217,728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67,704 |

显示 archive sha256：
`439c36b35224c7c5e058acff87c96e466261540bd00eae0bc8ef5b8a67a228d4`；
probe 源 sha256：`dd275b97…`；编译副本
`build/native-legacy-display/NativeLegacyDisplay.cpp`：
`cca40887…`；payload 内 kernel sha256：`d4da9a4b…`。

## 5. 上机期望

```
kona legacy-display: gop raw=0x9c000001 aligned=0x9c000000 w=1080 h=2376 stride=4320 depth=32 bytes=10264320
kona legacy-display: disp0 deviceMemoryCount=1
kona legacy-display: disp0 published class=AppleARMIODevice name=disp0 path=IOService:/ArmDTPlatform/disp0
kona legacy-display: attach(disp0)=1
kona legacy-display: slot=335 called (stub)
kona legacy-display: startHardware base=0x9c000001 w=1080 h=2376 stride=4320
kona legacy-display: gop mapping display=… phys=0x9c000000 len=0x9c9f00 1080x2376
kona legacy-display: start(original path, disp0)=1
kona legacy-display: isMainDisplay=1
kona legacy-display: kona-legacy-register=0 (present=1)
kona legacy-display: start succeeded; registerService deferred (kona-legacy-register=0)
```

（`startHardware base=` 的 hook 读 PE_current_console，仍会显示 raw
0x9c000001；真正传给 IODeviceMemory 的 aligned 值看上一行 `gop raw/aligned`。）

只要 `disp0 deviceMemoryCount=1`、`phys=0x9c000000`、`start=1` 且无 panic，
下一版把 `kona-legacy-register=1` 打开验证 registry。

## 6. 改动文件

- `scripts/LegacyDisplayProbe.cpp`：删除 PE_state 写；gop raw/aligned 日志；
  4K 对齐断言与跳过；保留 kona-legacy-register 门控
- `scripts/build-gop-legacy-display.py`：编译带 4K mask 的
  `NativeLegacyDisplay.cpp` 副本（official checkout 不动），report 记录副本 hash
- `docs/boot-ufs53g/`：header、original-bindings.S、build-report.json、
  编译副本
- `docs/boot-ufs53g.md`、`docs/boot-ufs53g.json`
- payload：`kona-legacy-start=1 kona-legacy-register=0`、`build-tag=ufs53g`，
  官方参数与 phase=4/pm=1 不变
