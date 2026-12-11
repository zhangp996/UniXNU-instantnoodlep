# boot-ufs53f：对齐 GOP base、暂缓 registerService（先验证 map）

ufs53e 实机：startHardware 已成功（gop mapping 打印），随后在
`registration observed` 之后 panic。离线结论：panic 不是 map 失败，而是
registerService 触发的 family 交换/默认 surface 记账路径把
`0x100000` 当作 IOSurface 对象传进了 IOSurface kext。本轮修正 base
对齐，并把 registerService 默认关闭，只保留 map + 打印验证。

## 1. panic 符号化（IOSurface，不是 family）

ufs53e 的 kernel.json extents：

| 模块 | 段 | 范围 |
| --- | --- | --- |
| `com.apple.iokit.IOSurface` | `__TEXT_EXEC` | `0xfffffff004c7a000` – `0xfffffff004c9d8a4` |
| `com.apple.iokit.IOMobileGraphicsFamily` | `__TEXT_EXEC` | `0xfffffff004e29000` – `0xfffffff004e5d544` |

- `pc=0xfffffff004c869bc` 在 **IOSurface** `__TEXT_EXEC`，偏移 `0xc9bc`
  （模块内函数起点 `0x4c869ac`）；
- `lr=0xfffffff004e4edf4` 在 family 内，位于局部函数
  `0x4e4ecf4` 之后另一个本地函数 `0x4e4ed64`（偏移 +0x90）；
  ABI 表最近槽是 285（`0x4e4ea10`），但 lr 本身属于 285 调用的本地 helper。

IOSurface 侧代码：

```
0xfffffff004c869ac  stp  x20, x19, [sp, #-0x20]!
0xfffffff004c869b8  mov  x19, x0
0xfffffff004c869bc  ldr  x0, [x0, #0x80]     ; ← pc；x0 = 0x100000
0xfffffff004c869c0  bl   0xfffffff004c9d2e0 ; lock 类调用
0xfffffff004c869c4  ldrb w8, [x19, #0x24]
...
```

`x0=x19=0x100000` 是这个 IOSurface 方法的 `this`（不是 1 MiB 长度的
copy）。`0x100000` 不是合法内核对象，`[0x100000+0x80]` 即 data abort。
该 IOSurface kext 的符号表被 strip，因此只能给模块+偏移，没有函数名。

## 2. 调用链：family 交换完成路径把 0x100000 当 surface

family 里 `0x4e4ed64` 是本地 helper：

```
0x4e4ed64  ... 保存 x0/x1/x2/x3
0x4e4ede8  ldur x0, [x29, #-0x40]   ; arg1 → surface
0x4e4edec  mov  w1, #1
0x4e4edf0  bl   0xfffffff004e5d1f0   ; 绑定桩
0x4e4edf4  stur w0, [x29, #-0x54]    ; ← lr
```

绑定桩 `0x4e5d1f0` → `0x601eb90` → `0xfffffff004c869ac`，就是上面的
IOSurface 方法。该 helper 的调用者：

```
0x4e4f52c  bl 0x4e4ed64   ; 位于原厂槽 331 的 +0xac
0x4e4f590  bl 0x4e4ed64   ; 位于原厂槽 332 的 +0x48
```

槽 331/332 是原厂 `completeCurrentSwap` / `applyStateRequest`（我们只把
它们作为基类调用声明并绑到原厂地址，cpp 并不 override）。也就是说这次
是原厂 **swap 完成/状态路径**调用了 `IOSurface::<lock>`，而传入的
surface 指针是 `0x100000`：

- `x22=0xfffffff62c546000`（instance+0x1000）是这一帧里的另一个指针，
  不是传给 IOSurface 的 this；
- `x20=disp0`、`x23=0xfffffff006023250`（Legacy `__ZTV-16`）只是上下文；
- 结论：**不是 IODeviceMemory/IOBufferMemoryDescriptor 的 1 MiB map/copy**，
  而是 swap 完成路径的 surface 槽里放着 `0x100000`（一个非指针值）。

这条路径由 `registration observed` 之后的注册/matching 记账触发，所以
ufs53f 先把 registerService 关掉，只验证 map。

## 3. base 对齐与长度

ufs53e 日志：`gop base=0x9c000001 ... stride=4320 ... bytes=10264320`，
map 打印 `phys=0x9c000001 len=0x9c9f00`。

- `PE_current_console()` 返回的 `PE_state.video.v_baseAddr` 带固件标志位
  （bit0=1）；scanout 物理基址必须 4 KiB 对齐；
- `0x9c000001 + 0x9c9f00` 的末页/长度会让下游 IODeviceMemory 使用者拿到
  非页对齐的物理范围；
- 长度本身 **0x9c9f00 = 10,264,320 = 4320 × 2376** 是对的（任务里写的
  `1080*2376*4=0x9C9C00` 是笔误；4320 是 stride，不是 width*4 的另一算法，
  两者数值一致为 0x9C9F00）。

ufs53f 修正：

1. probe 在任何 map 前把
   `PE_state.video.v_baseAddr &= ~0xFFF`（`kona_align_console()`），
   打印 `gop v_baseAddr raw=0x9c000001 aligned=0x9c000000`；
2. `kona_disp0_memory()` 用对齐后的 base 建
   `IODeviceMemory::withRange(base, stride*height)`，日志
   `gop raw=… base=0x9c000000 w=1080 h=2376 stride=4320 depth=32 bytes=10264320`；
3. 因为 cpp 的 `startHardware()` 比较
   `mapping->getPhysicalAddress() == video.v_baseAddr`，把 `PE_state.video`
   也对齐后，两边都是 `0x9c000000`，check 仍然成立。

## 4. registerService 暂停

`scripts/LegacyDisplayProbe.cpp` 新增 boot arg 门控：

```
kona-legacy-register=0  (默认 0)
```

- `start()==1` 时只打印
  `kona legacy-display: start succeeded; registerService deferred (kona-legacy-register=0)`；
- 只有 `kona-legacy-register=1` 才 `attach+registerService`，再打印
  registry/元类计数。

ufs53f payload 显式 `kona-legacy-register=0`，因此本轮 registry 里不会出现
`NativeLegacyDisplay`（这是设计目标：先确认 0x9c000000 的合法映射与长度，
再谈 register）。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53f.img`** | **`8737f4b9407b577534ae02b3cfda0a8e`** | `bf373471f8f43947a6ea8fb273f40004433c6ae186b95389e1e4ab1c7f2d2255` | 139,321,344 |
| `out-ufs52y/…/kernel/kernel.macho` | `73657001a9802f8cf986de4ad48c11ae` | `06f27e41b341a86ac8c769abaef03bbc00575640876ce0555ff487ce2af922a0` | 56,193,024 |
| `out-ufs52y/…/payload/payload.img` | `9782ace3d3081ae99e9c1f3acbb2dee3` | `d241011159e67c2688bdc538b84a9ac16c465196825297b206a77634bafc3625` | 134,217,728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67,704 |

显示 archive sha256：
`c20d676d8a57df261083cca189e3d6773c3b56edcd4543362d187cb27f6eeca2`；
probe 源 sha256：`d7fea222…`；payload 内 kernel sha256：
`a26c2736…`。

槽映射保持 ufs53e：21 init、188 getDotPitch、274 startHardware、
320 内联 getDisplayDimensions、335 日志桩、337 opaque。

## 6. 上机期望

```
kona legacy-display: gop v_baseAddr raw=0x9c000001 aligned=0x9c000000
kona legacy-display: gop raw=0x9c000001 base=0x9c000000 w=1080 h=2376 stride=4320 depth=32 bytes=10264320
kona legacy-display: disp0 deviceMemoryCount=1
...
kona legacy-display: slot=335 called (stub)
kona legacy-display: startHardware base=0x9c000000 w=1080 h=2376 stride=4320
kona legacy-display: gop mapping display=… phys=0x9c000000 len=0x9c9f00 1080x2376
kona legacy-display: start(original path, disp0)=1
kona legacy-display: isMainDisplay=1
kona legacy-display: kona-legacy-register=0 (present=1)
kona legacy-display: start succeeded; registerService deferred (kona-legacy-register=0)
```

判定：只要 `phys=0x9c000000`、`len=0x9c9f00`、`start=1`，且不再出现
registration 后的 panic，就说明 base/长度合法；下一版只把
`kona-legacy-register=1` 打开，让 registry 出现
`NativeLegacyDisplay`/`IOMobileFramebufferLegacy`。

## 7. 改动文件

- `scripts/LegacyDisplayProbe.cpp`：`kona_align_console()`；disp0 memory
  用对齐 base、stride*height；`kona-legacy-register` 门控（默认 0）
- `docs/boot-ufs53f/`：header、original-bindings.S、build-report.json
- `docs/boot-ufs53f.md`、`docs/boot-ufs53f.json`
- payload：新增 `kona-legacy-register=0`，`build-tag=ufs53f`，其余不变
