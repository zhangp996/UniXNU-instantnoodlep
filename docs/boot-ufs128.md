# boot-ufs128：内核只读探测 IOGraphicsFamily 候选路径（item 15 前置）

在已验证的延迟内核线程（`kona-bbdump` 的 backboardd dump 时机）里增加一个**只读**候选路径
探测：`vnode` 打开 / `vnode_getattr` / `vn_rdwr` 读前 4 KiB，按路径打印 `rv/size`，命中时
hex 打印头部 64 字节。不做 readdir、不挂载、不改镜像。显示不启动（`kona-custom=0`）。
本轮只本地构建，**未刷机**。

## 1. 实现

新增 `zzz-kext-find.patch`（设备补丁序列，`bsd/kern/kona_exc_diag.c`）：

- `kona_kextfind_paths[]`：5 个候选（4 个可执行文件 + 1 个 Info.plist），顺序即探测顺序；
- `kona_kextfind_run()`：对每个候选
  `kona_exc_cache_open()`（`vn_open`，只读）→ `vnode_getattr()` 取 `va_data_size` →
  打印 `kona kextfind: path=… rv=… size=0x…`；`rv==0 && size!=0` 时用
  `kona_exc_cache_read()`（`vn_rdwr`，`UIO_SYSSPACE`/`IO_NODELOCKED`）读 **4096 B**，
  取前 64 B hex，打印 `kona kextfind: found path=… size=0x… magic=0x… head=<hex>`；
- 挂点：`kona_bbdump_thread()` 里、`IOSleep(delay)` 之后、backboardd dump 之前；
  由 `kona-kextfind=1` 门控（默认 0 完全跳过）；
- `kona_bbdump_start()` 的启动条件从"必须 `kona-bbdump=1`"放宽为"`kona-bbdump` 或
  `kona-kextfind` 任一非 0"；线程里 `kona-bbdump=0` 时探针跑完即返回，**不流式 dump
  backboardd**，避免串口被淹没；
- 全部读取路径复用已验证的 `kona_exc_cache_*`（backboardd dump 同一套 `vn_rdwr`）；
  失败是 errno，不会内核 fault。

候选路径（与需求一致）：

```
/System/Library/Extensions/IOGraphicsFamily.kext/Contents/MacOS/IOGraphicsFamily
/System/Cryptexes/OS/System/Library/Extensions/IOGraphicsFamily.kext/Contents/MacOS/IOGraphicsFamily
/System/Volumes/Preboot/Cryptexes/OS/System/Library/Extensions/IOGraphicsFamily.kext/Contents/MacOS/IOGraphicsFamily
/private/preboot/Cryptexes/OS/System/Library/Extensions/IOGraphicsFamily.kext/Contents/MacOS/IOGraphicsFamily
/System/Library/Extensions/IOGraphicsFamily.kext/Contents/Info.plist
```

## 2. 构建时必须一起带上的补丁恢复（重要）

本次重新 `prepare` XNU 时发现：`bsd/kern/kona_exc_diag.c` 里 backboardd dump 那段代码
（`kona_bbdump_*`）以及 symbolicate 的 `kona-exec-sym` 门控、缓冲区尺寸等，**只存在于上一棵
被手工编辑过的 `.cache/xnu-work` 工作树里，任何 patch 都没有它的来源**。上一版镜像之所以
带它，是因为构建签名未变、`prepare` 直接复用了那棵树。新加 patch 会触发重新 prepare，
手工状态会静默丢失。

因此本次把该工作树里的实际代码恢复成 `zzz-kona-diag-recover.patch`（600 行 diff，只含
`bsd/kern/kona_exc_diag.c`），排在 `zzz-kext-find.patch` 之前。两者都通过了
`git apply --check`，ufs128 的 kernel.macho 里能检索到 `kona kextfind`（5 处）与
`IOGraphicsFamily.kext`（1 处）。今后任何全量重新 prepare 都必须保留这两个 patch。

**教训（必须写进流程）**：诊断代码不能只活在工作树里。`prepare()` 只在 patch 签名变化时
重建 XNU 工作树；签名不变就直接复用 `.cache/xnu-work`，手工改动会被后续镜像"继承"，
却没有任何记录；一旦新增 patch（哪怕无关）或更换 `--out`，这些改动会静默消失，而日志里
只会看到"补丁全部应用成功"。今后任何工作树内的手改都要当天转成 patch 进入 `series`，
并且构建后用 `grep` 内核二进制里的判据字符串（本次：`kona kextfind`、路径常量）确认
补丁真的在镜像里，而不是只看构建成功。

## 3. 启动参数（串口优先，qcom-usb-debug 最前）

payload 内 kernel args：

```
qcom-usb-debug=1 serial=3 boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1
kona-cs-attach-nocheck=1 cs_debug=1 kona-kextfind=1 kona-bbdump=0 kona-custom=0
kona-completion=0 build-tag=ufs128 -v debug=0x14e -no_slto_panic kextlog=0xfff
native-ufs-root=1 pmgr=2 kona-publish-reverse=1 smp=1 cpumask=0xff
armcpu-self-ipi=1 armcpu-spi-ipi=1
```

- 显示不启动：`kona-custom=0`、`kona-completion=0`，没有 `offline-legacy-*`/`kona-legacy-*`；
- 8 核：`smp=1 cpumask=0xff`（正式参数，未改）；
- 安全闸不变：`amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1
  cs_debug=1`（诊断 overlay 原样，未新增/放宽任何策略）；
- 线程延时用默认 150 s（与 ufs92 backboardd dump 成功时相同），探针在 SystemOS/Data
  mount 之后执行；
- 本镜像**不带** `kona-dump-path`：探针只读 4 KiB；确认路径存在后，下一版再把
  `kona-dump-path=<命中路径>` 放到参数最后做全量导出。

## 4. 判据（串口日志）

按探测顺序出现（rv 为 errno：0 成功、2 ENOENT、13 EACCES、20 ENOTDIR、62 ELOOP）：

```
kona bbdump: quiet=1 delay=150
kona kextfind: begin candidates=5
kona kextfind: path=/System/Library/Extensions/IOGraphicsFamily.kext/Contents/MacOS/IOGraphicsFamily rv=… size=0x…
kona kextfind: path=/System/Cryptexes/OS/System/Library/Extensions/IOGraphicsFamily.kext/Contents/MacOS/IOGraphicsFamily rv=… size=0x…
kona kextfind: path=/System/Volumes/Preboot/Cryptexes/OS/System/Library/Extensions/IOGraphicsFamily.kext/Contents/MacOS/IOGraphicsFamily rv=… size=0x…
kona kextfind: path=/private/preboot/Cryptexes/OS/System/Library/Extensions/IOGraphicsFamily.kext/Contents/MacOS/IOGraphicsFamily rv=… size=0x…
kona kextfind: path=/System/Library/Extensions/IOGraphicsFamily.kext/Contents/Info.plist rv=… size=0x…
kona kextfind: end
kona bbdump: skipped (kona-bbdump=0)
```

命中时多一行：

```
kona kextfind: found path=<命中路径> size=0x… magic=0xfeedfacf head=cffaedfe…
```

**判据**：任一候选路径 `rv=0` 且 `size>0`，且 `found` 行的 `magic=0xfeedfacf`（首 4 字节
`cf fa ed fe`）→ 文件存在且是 Mach-O，可进入 `kona-dump-path` 全量导出。
全部 `rv!=0` → 该路径在本次挂载布局下不可达，再考虑其它目录/镜像位置。

## 5. 四个 md5

构建走 `/opt/in2020/build.lock`（flock）、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs128.img`** | **`e8d9c5745dc6ce6afba6a00a5f0854ab`** | `84b7ad7dc55f5b7606ff32e5388990cd963fc44343bbb1c86ec7a15e71666d7f` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `5324beb8156e4e6d6b66e8ed5967fef5` | `74423a46a8b759ec3eb3ab94bc73cf2be167d4469018359e9f89ee17ae4fbad7` | 56184832 |
| `out-ufs52y/…/payload/payload.img` | `55389f4f204538f1d996333bee4ca301` | `543ef6c778e685a8507e85a458ed87d1b819feacd69bd6d7fbbd133e646f5d2f` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`cab0d166cf0d0e549b123b9c3764ecb84bb9ad37d37c145ade047c1a6f1241bf`；
ADT sha256：`2e230419a39794378baa4585083bcb84f3f79283a554d4e16db62dde780dc2c2`。

## 6. 边界

- 只读：`vn_open(FREAD)` + `vn_rdwr(UIO_READ, UIO_SYSSPACE, IO_NODELOCKED)`；
- 不改显示/输入/存储代码，不动 UFS 主线稳定补丁；`kona-bbdump=0` 时本线程只跑探针；
- 本轮只本地构建，未刷机，`hardware_tested=False`；上机确认后再决定是否做
  `kona-dump-path` 全量导出或转 AuxKC（阶段 1）。
