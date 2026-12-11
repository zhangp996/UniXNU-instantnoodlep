# boot-ufs53d：不是 pure 槽，是 `getDotPitch` 被放到了原厂 start 会调用的槽 335

ufs53c 实机：init 绑定生效，`commandGate-before-init=0`、
`init=1 commandGate-after-init=0xfffffff480538060`（非空）。随后 start 在
`pc=0xfffffff0079d43d8`、`lr=0xfffffff004e435c0` 崩溃。离线核对后，
**这不是 `__cxa_pure_virtual`，也不是 pure/guard 槽**，而是我们的推断映射把
`NativeLegacyDisplay::getDotPitch(uint32_t *)` 放到了槽 335，而原厂 start
用“无参数 void”语义调用槽 335，导致 `str wzr,[x1]` 写到垃圾指针。

## 1. 符号化：pc 在 `NativeLegacyDisplay::getDotPitch` 内

对 ufs53c 的 `mach.development.bcm2837.unstripped`：

```
0xfffffff0079d43d8 -> __ZN19NativeLegacyDisplay11getDotPitchEPj + 0x20
0xfffffff0079d43b8 -> __ZN19NativeLegacyDisplay11getDotPitchEPj + 0x0   (= x8)
```

`getDotPitch` 的反汇编：

```
0xfffffff0079d43b8  stp  x22, x21, [sp, #-0x30]!
...
0xfffffff0079d43d0  cbz  x1, 0xfffffff0079d445c          ; pitch == null -> return
0xfffffff0079d43d4  mov  x20, x1
0xfffffff0079d43d8  str  wzr, [x1]                       ; ← pc：x1 是垃圾
0xfffffff0079d43dc  ldr  x8, [x0]
0xfffffff0079d43e0  ldr  x8, [x8, #0x370]                ; getProvider
0xfffffff0079d43e4  blr  x8
```

`x6=0x6f666e4920677562`（ASCII `bug Info`）只是前面 `"IOMFB Debug Info"`
字符串相关的寄存器残留，不参与这条 store。

## 2. start 的调用点：槽 335，且只传 this

family 原厂 `start`（`0xfffffff004e428cc`）在 `lr` 之前：

```
0xfffffff004e435b0  ldr  x0, [sp, #0x98]      ; this
0xfffffff004e435b4  ldr  x8, [x0]             ; vptr
0xfffffff004e435b8  ldr  x8, [x8, #0xa78]     ; 0xa78/8 = slot 335
0xfffffff004e435bc  blr  x8                   ; 只给 x0，无 x1/x2
0xfffffff004e435c0  ldr  x0, [sp, #0x98]      ; lr
```

原厂槽 335（`0xfffffff004e5ac70`）本身是空 `void()`：

```
0xfffffff004e5ac70  sub  sp, sp, #0x10
0xfffffff004e5ac74  str  x0, [sp, #8]
0xfffffff004e5ac78  add  sp, sp, #0x10
0xfffffff004e5ac7c  ret
```

所以 start 期望槽 335 是无参 void、且允许什么都不做；我们把
`getDotPitch(uint32_t*)` 放上去后，x1 是上一条指令残留的垃圾，`str wzr,[x1]`
即 data abort。

完整列出 start 内通过 `this` vptr 的调用槽（`ldr x8,[x0]; ldr x8,[x8,#off]; blr`）：

```
88, 4, 111, 20, 18, 22, 5, 335, 274, 285, 61, 84, 239, 324, 276, 38, 271
```

其中只有 **335** 落在我们当前的 override 集合里；
**没有任何 pure 槽（211/212/242/243/292/293/321/322/329）被调用**，
`0x79d43d8` 也不是 `__cxa_pure_virtual`。pure/guard 假设可以从证据上排除。

## 3. 真正的 `getDotPitch` 是槽 188

- family 字符串 `dot-pitch` 在 `0xfffffff0041a28cd`；
- 整个 `__TEXT_EXEC` 里唯一 adrp/add 引用是 `0xfffffff004e53188`；
- 它属于槽 188（函数基址 `0xfffffff004e53128`，偏移 `+0x60`）：

```
0xfffffff004e53178  ldr  x0, [x8, #0x13e8]   ; provider
0xfffffff004e5317c  ldr  x8, [x0]
0xfffffff004e53180  ldr  x8, [x8, #0x118]    ; 槽 35 getProperty
0xfffffff004e53184  adrp x1, ...
0xfffffff004e53188  add  x1, x1, #0x8cd      ; "dot-pitch"
0xfffffff004e5318c  blr  x8
```

这也与 cpp 里原注释“original slot-188 caller passes a uint32_t output”
一致。此前“无证据、按声明顺序”放到 335 是错的。

## 4. 修正（ufs53d）

1. `getDotPitch` 从槽 335 移到 **槽 188**（证据：上面的 `dot-pitch` 引用）。
   对象 vtable 实测：

   ```
   slot 188 -> __ZN19NativeLegacyDisplay11getDotPitchEPj
   ```

2. 槽 335 改为 header 内联的**有日志安全桩**：

   ```cpp
   virtual void opaque335() {
       static bool once;
       if (!once) { once = true;
           IOLog("kona legacy-display: slot=335 called (stub)\n"); }
   }
   ```

   与原厂空 `void()` 语义一致，只多一行一次性日志；不再有签名不匹配的
   `getDotPitch` 写坏指针。
3. 槽 21 的原厂 `init` 绑定保留（`slot 21 ->
   __ZN25IOMobileFramebufferLegacy4initEP12OSDictionary`），gate 仍非空。
4. 其余推断槽 334（`isMainDisplay`）、336（`supportedFrameInfo`）、
   337（`startHardware`）**不在本次 start 的调用槽列表里**，本轮不动；
   若后续被调用且签名不符，按同一方法（原厂字符串/xref/调用点）先定槽再改。
5. start 失败策略不变：不 register/release/stop/terminate，实例与 disp0
   泄漏换命；guard 仍打印 + thread_terminate。官方参数全部保留。

ufs53d 的 `NativeLegacyDisplay.late.o`：

```
slot 21  -> __ZN25IOMobileFramebufferLegacy4initEP12OSDictionary
slot 188 -> __ZN19NativeLegacyDisplay11getDotPitchEPj
slot 335 -> __ZN25IOMobileFramebufferLegacy9opaque335Ev   （内联桩，不导入）
Legacy 未定义导入 = 157
```

（ufs53c 的 158 里含一个 `opaque188` 绑定；现在 188 被自有
`getDotPitch` 覆盖，少一个导入，属预期变化；`getDotPitch` 自身不再需要
Legacy 导入。）

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53d.img`** | **`dc1486cfbbc12b10b2f745f8c5f3e22a`** | `b47deecbfb8a59f9ae1cb4d7cf7aec3755c7a97a85d98005fe42fa2635f44e8c` | 139,321,344 |
| `out-ufs52y/…/kernel/kernel.macho` | `b4a9ff4ea714904419c0cec34b949e1a` | `1579c7fb35163007f07643c070e179b65bd69cb2708b57ff8568150429c5feda` | 56,176,640 |
| `out-ufs52y/…/payload/payload.img` | `f129aad2f3dcb99f48e5da6709eea2b8` | `c2f722c58e26a08cad3077f152a477fe90ad522d8ad1bc91f6da3fbcdf528d8a` | 134,217,728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67,704 |

显示 archive sha256：
`7f2d1d3459eccf913bd4bcf3c6447614aa85b5939c6b50da86cfac4ebaeb49f3`；
probe 源 sha256：`c5d1ac15…`；payload 内 kernel sha256：`c6f0e5f4…`。

## 6. 上机期望

```
kona legacy-display: commandGate-before-init=0
kona legacy-display: init=1 commandGate-after-init=0x…（非空）
kona legacy-display: kona-legacy-start=1 (present=1)
kona legacy-display: disp0 published class=AppleARMIODevice name=disp0 path=IOService:/ArmDTPlatform/disp0
kona legacy-display: attach(disp0)=1
virtual bool IOMobileFramebufferLegacy::start(IOService *)
IOMFB: driver commit:
kona legacy-display: slot=335 called (stub)      ← 新增，一次
… 原厂 start 的下一条 IOLog …
kona legacy-display: start(original path, disp0)=0|1
kona legacy-display: isMainDisplay=0|1
```

这次不猜硬件：槽 335 越过之后，原厂 start 打印的下一条 IOLog 就是下一步要
补的东西（`IOCoreSurfaceRoot`/`light-em-up`/DART/DPU）。

## 7. 改动文件

- `scripts/build-gop-legacy-display.py`：`getDotPitch` 槽 335→188（证据注释）；
  槽 335 生成内联日志桩；header 增加 `IOKit/IOLib.h`
- `docs/boot-ufs53d/`：header、original-bindings.S、build-report.json
- `docs/boot-ufs53d.md`、`docs/boot-ufs53d.json`
- payload：`build-tag=ufs53d`，其余参数不变
