# boot-ufs52p：从 dyld/backboardd 镜像里挖 IOKit 字符串证据

ufs52o 实机显示 backboardd **根本没来 open** 我们的 provider（只有
MobileGestaltHelper 打开后 `lines=0` 立即 close），SpringBoard 仍崩在
`FBSDisplayMonitor _initWithBookendObserver:transformer:+0x488`（no main display）。
本轮在 `kona_display_probe()` 里直接扫描共享缓存/磁盘镜像的 `__TEXT`，打印
backboardd / FrontBoardServices / FrontBoard 里与显示相关的 ASCII 字面量，
用来确定它们 matching 的类名与读取的属性。未刷机。

## 1. 实现（`bsd/kern/kona_exc_diag.c` + `osfmk/kern/kona_display.c`）

新 patch `patches/xnu/zzz-bbstr.patch`。

### 1.1 定位镜像与 `__TEXT`

`kona_display_cache_strings()`（非 static，`kona_display.c` 弱引用调用）：

- 复用 ufs52n 的 `kona_exc_cache_image_find()` 在**主缓存 + .01/.02/.03 子缓存**
  的 image 列表里按 path 后缀找镜像，拿到 mach-header 的缓存文件偏移；
- 读 Mach-O header（magic `0xfeedfacf`、`ncmds@16`、`sizeofcmds@20`），逐条
  读 load command 找 `LC_SEGMENT_64`（0x19）的 `__TEXT`，取
  `vmaddr/fileoff/filesize`（cache 镜像的段 fileoff 相对 mach header，所以扫描
  起点是 `mach_off + text_off`，打印地址用 unslid `vmaddr`）；
- **backboardd 是可执行文件，不在 dyld 缓存里**（任务按缓存 image 找，实机上
  大概率会 miss）：miss 时回落到磁盘
  `/usr/libexec/backboardd`，用同样的 Mach-O/`__TEXT` 解析扫描，日志标记
  `src=disk`（此时打印 `vaddr=`，是 Mach-O 的链接地址，不是运行时地址）；
- 扫描上限 8 MiB/镜像，16 KiB 读缓冲（静态 BSS），不占大内核栈。

### 1.2 字符串扫描与过滤

- 逐字节累积 `0x20..0x7e`、长度 4..96 的串；遇到非可打印字符结束；
- backboardd 过滤：
  `IOMobileFramebuffer`、`IOFramebuffer`、`IOFB`、`IOSurface`、`BackBoard`、
  `BKS`、`Display`、`main display`（每项最多 20 条）；
- FrontBoardServices / FrontBoard 只过滤 `Display`、`BKS`（每项 20 条）；
- 全局 FNV-1a 哈希去重（512 条），跨过滤项/镜像不重复打印；
- 输出：
  - `kona bbstr: image=… src=cache|disk file=… text=0x…+0x…`
  - `kona bbstr: img=… addr=0x… str=…`（disk 为 `vaddr=0x…`）
  - 每个镜像结尾 `kona bbstr: image=… printed=N`，总起止 `begin`/`done`。

### 1.3 调用点

`kona_display_probe()` 在 `native_legacy_display_publish()` 之后弱引用调用：

```c
{
	extern void kona_display_cache_strings(void) __attribute__((weak));

	if (kona_display_cache_strings != 0) {
		kona_display_cache_strings();
	}
}
```

## 2. 预期日志

```
kona bbstr: begin (backboardd / FrontBoardServices / FrontBoard)
kona bbstr: image=backboardd not found in cache (first=/System/Library/…)
kona bbstr: image=backboardd src=disk file=/usr/libexec/backboardd text=0x…+0x…
kona bbstr: img=backboardd vaddr=0x… str=…IOMobileFramebuffer…
…
kona bbstr: image=backboardd printed=N
kona bbstr: image=FrontBoardServices src=cache file=… text=0x…+0x…
kona bbstr: img=FrontBoardServices addr=0x… str=…Display…
…
kona bbstr: done
```

## 3. 判读

- backboardd 里出现 `IOMobileFramebuffer`/`IOFramebuffer` 字面量 ⇒ 它按类名
  matching（我们的 `IOMobileFramebufferLegacy` 已经是子类，理论上应能匹配）；
  若出现 `IOFramebuffer` 属性名（如 `IOFramebufferOpen`、`IOFBWidth`），就是
  它读取的键。
- 若 backboardd 里找不到 `IOMobileFramebuffer`，但 FrontBoardServices 里出现
  某个具体类名/属性（例如 `IOFramebuffer`、`IOFBDisplayMode`、
  `IOFramebufferService`），下一轮按该名字补 registry 属性/类名。
- backboardd 未 open 的原因很可能在它自己查找显示设备的路径（例如
  `IOServiceGetMatchingService` 的键不匹配，或它期望
  `IOService:/…/backboardd` 之外的 provider 拓扑）。字符串表会给出类名/键名。
- 若 backboardd 是断链（`__TEXT` 扫描为空或 `disk open failed`），下一轮可改扫
  `__cstring`/`__const` 或直接读 backboardd 的符号表（同 ufs52n 的 .symbols
  思路，但 backboardd 不在缓存，需磁盘 Mach-O 的 `LC_SYMTAB`）。

## 4. 保留项

- 类名链（IOMobileFramebuffer/Service/Legacy）+ `classchain findable`；
- 最小 `KonaFramebufferUserClient` 与 `kona fbclient:` 日志；
- 彩条、IOFB 属性、`abstract slot`/`unclassified slot`；
- ufs52n 的 `kona exc: sym` 符号化 + per-pid image 表；
- ufs52i/j 的 `kona exit:` 诊断；
- `kona-skip-ignition=1`、`offline-legacy-gop=1`、Data/carrier、
  trust cache 2820、`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`；
- 未刷机、未动持久 userdata。

## 5. 构建与四个 md5

```sh
cd /opt/in2020
UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 XNU_NATIVE_PAN=1 UNIXNU_DIAGNOSTIC_AMFI=1 \
XNU_NATIVE_LEGACY_DISPLAY=1 NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f -j 6 --data-ramdisk /opt/in2020/payload/data.dbr

UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 XNU_NATIVE_PAN=1 UNIXNU_DIAGNOSTIC_AMFI=1 NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU payload \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f -j 6 --data-ramdisk /opt/in2020/payload/data.dbr \
  --trust-cache /opt/in2020/boot/ufs50-trustcache.v2 \
  --uefi /opt/in2020/uefi-instantnoodlep \
  --kernel-arg kona-skip-ignition=1 --kernel-arg offline-legacy-gop=1 \
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52p

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52p.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52p.img`** | **`a1242fb7561659e08bb64f34201f12f5`** | `26eb011650a49ae41f28d40e2cb4fdc765cfc347030f2eff5829498791a5a5aa` |
| `out-ufs52f/.../kernel/kernel.macho` | `6a0e022d0ddbe46f9dc80244b205276d` | `e5ccbfb5b02bf8c9c8c3ab98f52191c3f0cc894067bf88116fc0ecf91b22e2bf` |
| `out-ufs52f/.../payload/payload.img` | `43bac7d2ee0d302ce4a31eeec5892c78` | `d55f9b98cf1d62da7a4e30b1848d3e2ee7b25456eeb54d884fb95ecc99fa6261` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。

静态核对：kernel/镜像含 `kona bbstr: begin`、`img=%s addr=`、
`img=%s vaddr=`（disk）、`not found in cache`、`src=cache`、`printed=%u`、
`done` 以及既有 `classchain findable`/`sym=%s+0x`/`fbclient: open` 串。

## 6. 限制与下一轮

- 只扫 `__TEXT` 前 8 MiB、仅 ASCII、4..96 长度；对象/常量可能在
  `__cstring`/`__const`（其实通常也在 `__TEXT`）之外，若命中过少可扩段。
- backboardd 不在 dyld 缓存时走 `/usr/libexec/backboardd` 磁盘回退；若该路径
  在 `kona_display_probe` 时不可读，日志会明确 `disk open failed`，下一轮改到
  更晚的进程上下文（如 launchd 起来后）再扫。
- 每过滤项 20 条 + 全局去重，可能截断；若关键串被截断，下一轮可只保留
  `IOMobileFramebuffer`/`IOFramebuffer` 两项并提高限额。
- 未实机验证本轮输出；无刷机、无 userdata 变更。

## 7. 改动文件

- `bsd/kern/kona_exc_diag.c`（新增 bbstr 扫描）
- `osfmk/kern/kona_display.c`（调用点）
- `patches/xnu/zzz-bbstr.patch`（新）+ `patches/xnu/series`
- `docs/boot-ufs52p.md`
