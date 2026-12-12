# boot-ufs97：写 family request 数组 +0x7F8/+0x258，completion=1

ufs85 只写标量 +0xD10/+0xC48，request 数组没写，基类 completion 拿不到记录。
ufs97 在 ufs94 稳定内核上补 request 数组，并启用 completion=1。未刷机。

## 1. request 数组

swap 线程每 tick：

- 标量：
  - `display+0xD10 = mach_absolute_time()`
  - `display+0xC48 += 1`
- 数组（与 `completeCurrentSwap` 的 `+0x7F8/+0x258` 布局一致）：
  - `index = n & 0x1F`（容量 32，mask 0x1f）
  - `*(u64*)(display + 0x7F8 + index*8) = time`
  - `*(u64*)(display + 0x258 + index*8) = counter`
- 日志（限频）：
  `kona display: ring idx=… mask=0x1f t=… c=…`

**不写 `+0x108/+0x110`。**

## 2. completion

- `kona-completion=0`（默认）：ufs76 stub；
- =1：调用 `IOMobileFramebufferLegacy::collectCompletionReports`，
  之后打印 count/words0/words1/rv：
  `kona display: completion(base) id=… n=… count=… words0=… words1=… rv=…`。

## 3. 保留

- deferred swap（t>=20）、TEST FRAME、/vram、IOFB、isMainDisplay、
  registerService、gc、8 核、安全闸；
- 显示基础仍是 ufs91/94 官方对照的板级路径；payload 用
  `kona-custom=1` 启动 swap 线程。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs97.img`** | **`fbc581e7437faabadec25d9771d72878`** | `d5f166d95ca58892a8c573d89d3360f4f954a170ee7f862a4769a05231ce6e0d` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `134a8e668a0509d5f029807788c3a568` | `975326469e6f0a595346cfe6cdc10ccdecf12b667bb8fc69415ad60e29765ced` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `28de9a8f51512d0a53c107cba159bd72` | `64a26fef04df132373c76af46e14529c8cff00907cdf356fc3f64e408188f045` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`deaa2ec3c27030028bbef4c7a2ad6eed724950a3056b46b60106f5f26acfb81d`；ADT sha256：
`963fa741cd73695f81d1785508227e9f303d362dcaf2cb1ee30516e5408cd079`；显示 archive sha256：`c302951ba42e093017f4058ebdd8271c2af6bee81a5774e9a00d9505fa64ad73`；probe 源 sha256：
`3bca583e0e662433e1e33ef187cf7fa51c12b07471eff4267f9927f95204139c`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`17b2ef105848f8798fbaf3d17446af1bf53ad7615e8379dcc17389dddf1fce3f`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=1 kona-swap-start=20 kona-completion=1 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs97 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- `collectCompletionReports` 返回非 0 记录（words0 非 0）；
- 若 userland 开始调用 completion/sel 3-6，即补上官方 3-frame stall 根因；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
