# boot-ufs85：基类 completion + family +0xD10/+0xC48 推进

ufs83/84 证明 SpringBoard 去问 `backboardd.display.services`、backboardd 只
open IOPMrootDomain，family 的 +0xD10/+0xC48 不前进。ufs85 移除我们自己的
completion stub/ring，让基类实现读 family ring；swap 线程推进真实
+0xD10/+0xC48。本地构建，未刷机。

## 1. completion 改为基类

- 移除 iOS `#else` stub 覆盖；
- 新覆盖只调用：
  ```
  return IOMobileFramebufferLegacy::collectCompletionReports(
      swapID, request, count, index);
  ```
- 因此运行的是 family 基类实现，读 family swap ring。

## 2. family 字段推进

- deferred swap 线程（t>=20）每 tick：
  ```
  display+0xD10 = mach_absolute_time();   // family time
  display+0xC48 += 1;                     // family count
  ```
- 打印 `kona display: swap n=… family_time=0x… family_count=0x…`；
- 这两个偏移来自 `completeCurrentSwap` 反汇编
  （`ldr x9,[x8,#0xd10]`、`ldr x8,[x8,#0xc48]`），不是 `+0x108`。

## 3. completeCurrentSwap 说明

`completeCurrentSwap` @ `0xfffffff004e4f480` 需要 swap request + index，把
`this+0xD10/+0xC48` 拷到 `request+0x7f8/0x258`。我们线程没有 userland
request 对象，所以推进它读取的源字段；基类 completion 因而能看到非 0
words0。这是没有构造完整 original swap request 时最接近的本地近似。

## 4. 保留

deferred swap、TEST FRAME、completion 基类、ioconnect/SpringBoard rings、
/vram、IOFB、isMainDisplay、registerService、client 拦截、gc、8 核、安全闸。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs85.img`** | **`1cb8227e6f8edb234361b71f833a06cf`** | `5b7d19f3e3674991983e106c2072914c339b42655160ad7bf85130c62bf0501c` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `c97ebf3e51044f5efa22bdd3df23661c` | `a2eede61a0f017ec25ca1731d035d79aeb8363e3a063632179cf7ccd0bc17052` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `25978025579243f688037b064a3156ae` | `2b9379db293c057486484be87db6f786c08695f1e49115e14ede56eb082cf66e` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`82faa7e642b30aac03793c6a4fcb11334b4877957793661fcbf1163b83203111`；ADT sha256：
`bb18264b61df08162806c22bf1919a48b8629dd2ee156cbbb74c72063f3c57a1`；显示 archive sha256：`5dc271b1220921cd27eb5794977b8aad2f8800ad32c74d9e065fbee069af592e`；probe 源 sha256：
`0b8233e7e438b280467eab947fc79bd23ca97f2b6cf05ed6ed7d9651bc4173f5`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`dd4141786e9340251c17689f87f803210bc8e2146b30bab3a9d7a2640fd97bea`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-swap-start=20 kona-completion=1 build-tag=ufs85 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据

- `+0xD10/+0xC48` 随 swap 前进（family_time/family_count 日志）；
- completion 基类返回非 0 words0；
- 出现 sel 3/4/5/6 或 backboardd open；
- 用户态仍正常（check_np OK / boot task）；
- 若 +0xD10/+0xC48 写入又 panic，立即回到不写版本（ufs83 基线）；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
