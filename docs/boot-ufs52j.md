# boot-ufs52j：SpringBoard EXC_BREAKPOINT 异常现场诊断

ufs52i（`17cecffd`）实机证据：`xsig=5`（SIGTRAP）、`exc=0x6`
（EXC_BREAKPOINT）、`excode=0x1`、`subcode/pc=0x1ec387c20`，且每次崩溃 pc
相同——这是用户态执行 `brk` 主动陷入（Swift `fatalError` / `os_crash`）。
本轮只加**异常现场**诊断（只读、限频），不做 GPU 接入；provider、backboardd、
彩条、既有诊断保持不变。

## 1. 本轮改动（新 kernel patch `patches/xnu/zzz-exc-diag.patch`）

### 1.1 `osfmk/arm64/sleh.c`（用户 `brk` 入口）

在 `handle_breakpoint()`（仅用户态 `brk`/AArch32 BKPT/EL0 硬件断点走这里，
内核 `brk` 走 `handle_kernel_breakpoint()`，不触发本诊断）里、
`boot_progress_user_breakpoint()` 之后、`exception_triage()` 之前调用：

```c
extern void kona_exc_breakpoint(void *state);
...
	boot_progress_user_breakpoint(state, esr);
	kona_exc_breakpoint(state);
```

### 1.2 新文件 `bsd/kern/kona_exc_diag.c`

只对 comm 为 `SpringBoard / backboardd / WindowServer / contextstored /
donotdisturbd / biomed` 的进程，每个 comm **前 3 次** EXC_BREAKPOINT 打印：

1. 基本现场：
   `kona exc: break comm=%s pid=%d pc=0x%llx lr=0x%llx fp=0x%llx`
2. `pc` 处 16 字节、`lr` 处 16 字节（`copyin`，失败打印 errno），并解码首条
   指令：
   `kona exc: pcbytes errno=0 first=0xd4200020 brk=1 imm=1`
   （`brk #1` 编码 `0xD4200020`；`brk` 掩码判断 `(instr & 0xFFE0001F)
   == 0xD4200000`）。
3. 共享缓存位置：
   `kona exc: sr base=0x… size=0x… slide=0x… pc-base=0x… pc-slide=0x…`
   （base/size/slide 通过新增的 `kona_sr_geometry()` 从 shared region 取，
   bsd 侧看不到 `MACH_KERNEL_PRIVATE` 的 `struct vm_shared_region`）。
4. 缓存映射区间：从 dyld shared cache 文件头解析 `mappingOffset/mappingCount`
   与 `dyld_cache_mapping_info[]`（address/size/fileOffset），先打印表：
   `kona exc: cachemap file=… maps=N` 和
   `kona exc: sr map[i] addr=0x… size=0x… off=0x…`；
   pc 命中时打印
   `kona exc: in kona sr map[i] addr=… size=… off=… fileoff=0x…`
   （`fileoff = map.fileOffset + (pc - sr_slide - map.address)`）。
5. 缓存文件内 64 字节：按上面的 `fileoff` 用内核 `vn_open/vn_rdwr` 读取并打印
   `kona exc: file64=…` / `file64 errno=… first=… brk=… imm=…`（离线确认该
   地址确实是 `brk` 而不是数据/别的指令）。
6. `dyld_all_image_infos`：`task_get_all_image_info_addr(current_task())`
   → copyin 头部 → 遍历 `infoArray`（最多 512 条，每条
   `{imageLoadAddress, imageFilePath, imageFileModDate}`），打印
   `kona exc: dyldinfo addr=… version=… count=… loaded=…`，再按“最大的
   image base ≤ pc 且 < 下一个 image base”定位包含 pc 的镜像：
   `kona exc: image pc=0x… base=0x… path=/System/Library/…`；取不到时打印
   `dyldinfo addr=0 errno=…` 或 `image unavailable state=… errno=…`。
7. 8 层 fp 链：从 `fp`（x29）起每层 `copyin(fp, {next_fp, ret_lr})`，打印
   `kona exc: fp[%d] fp=… ret=… base=… img=…`；`next_fp` 为 0/非递增/未对齐
   或 copyin 失败即停（失败打印 `stop errno=`）。镜像基址取 dyld 表；
   shared cache 帧若不在 dyld 表里，回退到命中的缓存映射运行时基址
   （`map.address + sr_slide`）。

### 1.3 `osfmk/vm/vm_shared_region.c`

新增导出（放在已有 `kona_sr_state()` 旁边）：

```c
void kona_sr_geometry(vm_shared_region_t sr, uint64_t *base,
    uint64_t *size, uint64_t *slide);
```

### 1.4 `bsd/conf/files`

新增 `bsd/kern/kona_exc_diag.c standard`。

## 2. 期望日志（以 ufs52i 的 pc=0x1ec387c20 为例）

```
kona exc: break comm=SpringBoard pid=26 pc=0x1ec387c20 lr=0x… fp=0x…
kona exc: pcbytes errno=0 first=0xd4200020 brk=1 imm=1
kona exc: lrbytes errno=0
kona exc: sr base=0x… size=0x… slide=0x… pc-base=0x… pc-slide=0x…
kona exc: cachemap file=/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64 maps=N
kona exc: sr map[0] addr=0x… size=0x… off=0x…
…
kona exc: in kona sr map[i] addr=0x… size=0x… off=0x… fileoff=0x…
kona exc: file64=…（64 字节）…
kona exc: file64 errno=0 first=0xd4200020 brk=1 imm=1
kona exc: dyldinfo addr=0x… version=… count=… loaded=…
kona exc: image pc=0x1ec387c20 base=0x… path=…
kona exc: fp[0] fp=0x… ret=0x… base=0x… img=…
kona exc: fp[1] fp=0x… ret=0x… base=0x… img=…
…（最多 8 层，取不到即停）
```

判读要点：

- `brk=1 imm=1` + 固定 pc ⇒ Swift/`os_crash` 主动陷入；`imm` 可区分编译器
  生成的 trap 立即数。
- `image … path=` 直接告诉是 SpringBoard 自身还是某个框架（如
  libswiftCore / UIKitCore）里的断言点；fp 链给出调用者。
- `file64 brk=1` 与 `pcbytes brk=1` 一致 ⇒ 缓存映射/slide 计算正确；若
  `file64 brk=0` 或 `pc-slide` 越界，说明 slide/映射假设与此 boot 不符，
  本行本身就是判据。
- 若 `dyldinfo addr=0` 或 copyin errno≠0，只影响镜像名与 fp 的模块基址，
  不影响 brk 结论。

## 3. 保留项（未改）

- display provider：slot 141 原厂 `newUserClient`（payload 中
  `legacy-userclient=1`）、registry、audit、guard、彩条；
- ufs52i 的 `kona exit:` 进程退出诊断与 clues；
- `kona-skip-ignition=1`、`offline-legacy-gop=1`、Data/carrier、
  trust cache 2820、`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`；
- 未刷机、未动持久 userdata。

## 4. 构建与四个 md5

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
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52j

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52j.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52j.img`** | **`6a3b544c9c411ae813d41a3407f9b99d`** | `4f04bf9e1bbb700062ac7107590d17fe2f821e8b1d1d98d68c0eeecbc80f9e3d` |
| `out-ufs52f/.../kernel/kernel.macho` | `c212f05a89178c831692f7f1bdb045b6` | `81a5ac37d7afaa74c64950192fe5ba1cc48d4ed375d68a09dd98b891d3b40dfb` |
| `out-ufs52f/.../payload/payload.img` | `e82e0b08e6a999f269487175803dd9b2` | `a9acd9d5969b55be6f0a6c5386f29a33339ba1dcb33fc9b5ab0f428d7495c1aa` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。

静态核对（构建产物）：kernel 与 boot 镜像含
`_kona_exc_breakpoint`、`_kona_sr_geometry`，以及
`kona exc: break …`、`kona exc: pcbytes …`、`kona exc: sr base …`、
`kona exc: cachemap …`、`kona exc: sr map[i] …`、`kona exc: file64 …`、
`kona exc: dyldinfo …`、`kona exc: image pc …`、`kona exc: fp[…] …`
全部字符串；provider 的 `registered class=NativeLegacyDisplay`、
`newUserClient created class`、ufs52i 的 `kona exit: clues …` 仍在。

## 5. 限制

- dyld 镜像路径只读**当前崩溃任务**（`current_task()`）的
  `dyld_all_image_infos`；取不到只打印尝试与 errno，不切换到 pid1。
- 缓存文件读取（64 字节）发生在异常上下文里的同步 vn_open/vn_read；目标
  进程在 EL0 崩溃、无内核锁，已按“每 comm 前 3 次”限频。
- 每个 comm 只诊断前 3 次 EXC_BREAKPOINT；pc 固定时 3 次足以给出完整现场。
- launchd 的 job 标签是用户态输出，内核不可见；本轮仍由 ufs52i 的
  `kona job: display-related exec` 标出 display 相关 exec 路径。

## 6. 改动文件

- `patches/xnu/zzz-exc-diag.patch`（新增；含新文件
  `bsd/kern/kona_exc_diag.c`）
- `patches/xnu/series`（追加一行）
- `docs/boot-ufs52j.md`
