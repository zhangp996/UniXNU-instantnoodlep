# boot-ufs52i：进程退出信号/退出码诊断

ufs52h（`aafd19e1`）实机显示 provider 注册并工作，但 `unclassified slot` 计数为 0、
`backboardd`/`WindowServer` 从未出现，SpringBoard 在
`setting platform binary on task: pid = 117` 之后立即崩溃（`Too many corpses`）。
本轮**不猜显示路径**，只加进程退出诊断：拿到 SpringBoard（及 contextstored /
donotdisturbd / biomed）的**信号、退出码、最后 syscall、最后用户 PC、exit reason**，
并在 `Process[N] crashed` 处补 syscall/exec 线索；provider 与全部既有诊断保持不变。

## 1. 本轮改动（新 kernel patch `patches/xnu/zzz-exit-diag.patch`）

### 1.1 新文件 `bsd/kern/kona_exit_diag.c`

- 每 pid 一个小环（64 槽，`pid & 63`）：最近 **3 个 syscall code** + 最近一次 exec path；
- 每 comm 打印预算 **3 次**（crash loop 不会刷屏）；
- `kona_exit_note_exec()` 对路径含 `backboard`/`WindowServer`/`display` 的 exec 打印
  `kona job: display-related exec pid=… path=…`（见第 4 节的限制）。

### 1.2 `bsd/kern/kern_exit.c`

在 `proc_prepareexit()`（所有退出都经过、且仍有 `rv` 与用户态寄存器）顶部调用
`kona_exit_probe(p, rv)`；仅对 comm 为
`SpringBoard / backboardd / WindowServer / contextstored / donotdisturbd / biomed`
的进程打印，每个 comm 前 3 次：

```
kona exit: comm=SpringBoard pid=117 status=0x… xsig=… xcode=… last_syscall=… lastpc=0x…
kona exit: reason comm=SpringBoard pid=117 exitreason=… ns=… code=0x… csflags=0x… exc=0x… excode=0x… subcode=0x…
```

字段含义：

- `status`：XNU 的 wait 状态字（`rv`）；`xsig = WTERMSIG(rv)`（正常退出为 0），
  `xcode = WEXITSTATUS(rv)`（被信号杀死时为 0）。常见 `xsig`：11 SIGSEGV、
  6 SIGABRT、4 SIGILL、5 SIGTRAP、10 SIGBUS、9 SIGKILL。
- `last_syscall`：该 pid 最后一次进入 unix syscall 的 code（`-1` 表示退出前没有
  记录到 syscall，例如纯信号/异常路径）。
- `lastpc`：退出线程的用户态 PC（`backtrace_user()`；只有退出者是当前线程时才读）。
- 第二行 `reason`：`exitreason` 表示是否带 os_reason，`ns/code` 是
  `p_exit_reason` 的 namespace/code（能被 AMFI/CodeSign 置位），`csflags` 是进程
  代码签名 flags（`CS_KILLED` 等可解释“被签名策略杀掉”），`exc/excode/subcode`
  是 `uthread.uu_exception / uu_code / uu_subcode`（异常类型与 fault 地址/子码）。

### 1.3 `Process[N] crashed` 处的线索

`proc_prepareexit()` 里 `task_mark_corpse()` 失败、准备打印
`Process[N] crashed: … Too many corpses being created.` 之前，先打印该 pid 的
syscall/exec 线索（有就打印，没有打印 `none`）：

```
kona exit: clues pid=117 comm=SpringBoard exec=/System/Library/CoreServices/SpringBoard.app/SpringBoard syscalls=open(5),mmap(197),sysctl(202)
```

`syscalls=` 是最多 3 条（按时间顺序）带名字的 syscall code；`exec=` 是该 pid 最近
一次成功 exec 的路径。

### 1.4 `bsd/dev/arm/systemcalls.c`

`unix_syscall` 入口记录 `kona_exit_note_syscall(proc_getpid(proc), code)`（pid>0）；
导出 `kona_exit_syscall_name(code)`（复用已有的 `kona_sc_name()` 映射，含 mach trap）。
这给 `last_syscall` 和 clues 提供“退出前最后一次 syscall”的数据（`uthread->syscall_code`
在异常/信号退出时会被清 0，所以不能只靠它）。

### 1.5 `bsd/kern/kern_exec.c`

`exec_activate_image()` 激活成功后记录
`kona_exit_note_exec(proc_getpid(p), excpath)`（clues 的 `exec=` 来源），并在路径含
display 关键字时打印 `kona job: display-related exec`。

### 1.6 `bsd/conf/files`

新增 `bsd/kern/kona_exit_diag.c standard`。

## 2. 保留项（未改）

- display provider：slot 141 原厂 `newUserClient`（`legacy-userclient=1` 在 payload 中）、
  registry 注册、audit、`unclassified slot=…` guard、彩条 fallback 全部保留；
- `kona-skip-ignition=1`、`offline-legacy-gop=1`、Data/carrier、trust cache 2820
  （`ufs50-trustcache.v2`）、`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1` 不变；
- 未刷机、未动持久 userdata。

## 3. 构建与四个 md5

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
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52i

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52i.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52i.img`** | **`17cecffdcba0d9bbbfad0231c600680d`** | `4ceb1be0205c077be671d39ab9bfa28bc1254e95f27b3807352579b9e0ce836f` |
| `out-ufs52f/.../kernel/kernel.macho` | `03437c10fe60fe8e2ca82ab3ed79a155` | `90f4f2b6912aa1230673bd5f59ecc48f689cb381adcb057ebae3c9ecf001b412` |
| `out-ufs52f/.../payload/payload.img` | `e6be9a5a751da88bec0cad24d266e4d8` | `bed9021ac92c25a4ed1967d5fed03d4d32cf14d2f5e7fcf70a57f9282d4506ed` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。

静态核对（构建产物）：

- kernel 中有 `_kona_exit_note_syscall/_note_exec/_last_syscall/_last_exec/_history/_
  rate_allow/_syscall_name`，字符串
  `kona exit: comm=%s pid=%d status=0x%x xsig=%d xcode=%d last_syscall=%d lastpc=0x%llx`、
  `kona exit: reason …`、`kona exit: clues …`、`kona job: display-related exec …`；
- display provider 的 `registered class=NativeLegacyDisplay`、`newUserClient created class`
  与 `kOriginalVtable[141]=0xfffffff004e44840` 仍在（未受本轮 patch 影响）。

## 4. 关于 launchd job 名（限制说明）

launchd 的 job 标签（如 `com.apple.backboardd`）是**用户态**打印的，内核无法重排
用户态行。内核能做的是在 **exec** 时给出可判定的路径标记：路径含
`backboard` / `WindowServer` / `display` 时单独打印
`kona job: display-related exec pid=… path=…`（例如 `/usr/libexec/backboardd`、
`…/WindowServer`、`…/displaypolicyd`），一行即可在日志里把 display 相关 job 标出。
`backboardd` 是否本就不该启动，需要结合本轮回传的 launchd 用户态 job 列表与本标记
一起判断。

## 5. 下一步（需 boot-ufs52i 实机日志）

1. 取 `kona exit: comm=SpringBoard … xsig=… xcode=… lastpc=…`：
   `xsig=11/10/4/5` → 用户态地址/指令异常（可能缺 GPU/显示依赖或 dyld 失败）；
   `xsig=9/6 + csflags&CS_KILLED` 或 `reason ns/code` 非 0 → 签名/权限策略；
   `xcode` 非 0 → 进程自己退出（看 reason）。
2. 看崩溃前 3 条 syscall 与 exec path（`clues`），定位死在哪个启动阶段。
3. 看 `kona job: display-related exec` 是否出现（backboardd/WindowServer 是否被
   launchd 拉起），再决定下一轮是补 GPU/显示依赖还是先修进程启动。

未做：刷机、实机日志采集、userdata 变更、slot 实现扩展。

## 6. 改动文件

- `patches/xnu/zzz-exit-diag.patch`（新增；含新文件 `bsd/kern/kona_exit_diag.c`）
- `patches/xnu/series`（追加一行）
- `docs/boot-ufs52i.md`
