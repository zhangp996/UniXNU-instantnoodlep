# 整改记录：IN2020 文档审计 P0/P1（2026-12-11）

> **分支说明（clean main）**：本文件同时存在于两个分支。`audit/item14-diagnostic-split`（设备仓 `cc24e44`/`ef0fcdd`、核心仓 `8dfbd22`）是完整整改，包含 gated 的 `zzz-rootauth-bypass` 与 `zzz-map-track`（attach-nocheck）补丁；`audit/item14-clean`（本节所在分支）基于 `origin/main`，**只接收生产侧改动**，不含任何 `zzz-*`、不含 KonaUfs bindings/storage audit/sheng PMGR 构建管线。诊断与绕过补丁留在 UFS bring-up 分支（`feat/pmgr-nub` 与 UFS 主线），main 上不存在绕过路径。main 的合入清单与可构建性状态见 §11、§12。


- 依据：`/opt/in2020/docs-audit/report.md` 第 9 节（审计发现 A1-A5、B1-B8、C1-C5）
- 范围：只改本地仓库与配置；**未构建启动镜像、未刷机、未上机、未动 userdata**
- 基线：§1-§10 的实测来自 UFS bring-up 分支（核心仓 `ae3a69d…`、设备仓 `61023c1…` 加上当时未提交的整改）；clean main 分支的基线是 `origin/main`（设备 `e41945f…`、核心 `30e1655…`），见 §11。
- 验证方式见第 7 节：全新 clone 应用 81 条补丁；正式与诊断两套参数各自 `build kernel` + `build payload` 通过；`.config` 两套完全相同；`porting-record.py check` 通过。

---

## 1. P0：诊断/生产边界（board.toml 参数拆分）

### 改前

`board.toml` 的正式行同时携带 17 个参数，其中 6 个是安全/诊断开关：

```
-v debug=0x14e boot-progress=2 amfi_get_out_of_my_way=1 -no_slto_panic
kt_fixed_zones=120 disable-watchdogd=1 build-tag=boot-ufs kextlog=0xfff
native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-cryptex-mount=1
kona-allow-unverified=1 kona-publish-reverse=1 cs_debug=1 gop-console=1
```

审计结论 A1/A2/A3：AMFI 关闭、root 认证降级、CS 策略绕过都随正式参数进入镜像。

### 改后

正式集合（`board.toml:159`，注释见 `:134-158`）：

```
-v debug=0x14e boot-progress=1 -no_slto_panic kextlog=0xfff
native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 build-tag=in2020
```

诊断集合（新增 `configs/diagnostic.toml:24-31`，只能通过 `--config` 叠加）：

```
boot-progress=2 build-tag=diag amfi_get_out_of_my_way=1
kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1
```

规则：`[build] kernel_args` 覆盖 `board.toml` 同名项并追加其余项（`scripts/unixnu/config.py:53-63`、`scripts/unixnu/payload.py:244`），所以诊断镜像的完整行是诊断项在前、正式项其余部分在后（见 7.3 实测行）。正式打包脚本不传 `--config`，因此正式负载永远不带诊断项。

一并删除的无效参数（审计 C3）：`kt_fixed_zones`、`disable-watchdogd`、`gop-console`、`kona-cryptex-mount` 在本构建没有解析点。**`pmgr=2` 保留**：整改过程中发现审计把它判为惰性是错误的——payload 的 `check_native_root` 要求 native-UFS-root 启动必须恰好一个 `pmgr=2`，且内核必须导出 `_sheng_pmgr_run`（`scripts/unixnu/payload.py:172-189`；正式内核 `llvm-nm` 有 `_sheng_pmgr_run`）。`boot-progress` 也确认有效（`zzz-boot-progress.patch` 在设备序列里，解析点补丁第 714 行；审计 B1）。

记录同步：`porting.toml:350-351`（正式/诊断清单）、`:363`（安全后果与移除条件）、`:365`（PGZ 结论）、`:374-375`（host 证据）。

---

## 2. P0：AMFI 跳过补丁改为仅诊断镜像

### 改前

- `profiles/os/ios-16.5-20F66/profile.toml` 的 `[kernel.prelink] patches` 无条件包含 `scripts/patch-amfi-skip-init.py`。
- 每次预链接都把 `0x4935914` 的 `bl` 改成 `b 0x493586c`（AMFI ConfigurationSettings 初始化被跳过），正式内核也带这一字节改动。

### 改后

- OS profile：`"patches" = []`，新增 `"diagnostic_patches" = ["scripts/patch-amfi-skip-init.py"]`（`profile.toml:84-89`）。
- 构建器：`scripts/unixnu/kernel.py:389-411` 只在 `UNIXNU_DIAGNOSTIC_AMFI=1` 时把 `diagnostic_patches` 追加到补丁列表，并把 `diagnostic_amfi` 写进 `prelink_key` 与 `kernel.json` 的 `prelink_inputs`——切换开关会强制重新预链接，不会复用旧候选。
- 正式路径依赖预链接的 ApplePMGR（root 列表含 `com.apple.driver.ApplePMGR`）满足 AMFI 初始化，不再跳过 init。

### 证据（实测字节）

| 模式 | kernel.macho sha256 | `0x1a24914`（VA `0xFFFFFFF004935914`） | kernel.json |
| --- | --- | --- | --- |
| 正式 | `6d81256f71e7fe6bff58a7fcc078997406f6cccb6d67c7a5cff5090ab911210e` | `4b630094` = `0x9400634b`（原始 bl） | `prelink_inputs.patches=[]`、`diagnostic_amfi=false` |
| 诊断 | `bb88552f4b650bdea43c2bc0b8d63e6e925bddbbddca35c0f4bcbb0a283c9a49` | `d6ffff17` = `0x17ffffd6`（b epilogue） | `prelink_inputs.patches=[patch-amfi-skip-init.py]`、`diagnostic_amfi=true` |

---

## 3. P0：rootauth panic 降级门控

### 改前（`zzz-rootauth-bypass.patch`）

```c
boolean_t bypass_requested =
    (PE_parse_boot_argn("kona-rootauth-bypass", &bypass, sizeof(bypass)) && bypass) ||
    (PE_parse_boot_argn("native-ufs-root", &bypass, sizeof(bypass)) && bypass);
```

`native-ufs-root=1` 是正式路径选择器，因此正式启动会自动降级 root 认证 panic。

### 改后（补丁第 19-20 行）

```c
boolean_t bypass_requested =
    PE_parse_boot_argn("kona-allow-unverified", &bypass, sizeof(bypass)) && bypass == 1;
```

- 只有诊断参数 `kona-allow-unverified=1` 才降级；正式参数下保持 stock panic。
- `native-ufs-root=1` 与 `kona-rootauth-bypass` 都不再改变认证结论。
- 系列注释同步（`patches/xnu/series:11-15`）。

结果：正式镜像在无 iBoot 签名 root hash 的现状下会在 `rootvp not authenticated after mounting` 处 panic——这是要求的行为，已写入 `porting.toml` 的 `limits` 与 `next_action`。

---

## 4. P0：`kona_cs_attach_nocheck()` 门控

### 改前（`zzz-map-track.patch`，`kern_exec.c` 回退路径）

```c
KONA_BOTH("kona cs: cache blob add FAIL ... attach without policy\n", path, error);
blob = 0;
... error = kona_cs_attach_nocheck(nd.ni_vp, &addr, blob_size);
```

`ubc_cs_blob_add()` 一失败就直接绕过 MACF/AMFI 策略把 cs_blob 挂到 vnode，无任何启动参数门控。

### 改后（补丁第 225-238 行）

```c
int nocheck = 0;
boolean_t attach_nocheck =
    PE_parse_boot_argn("kona-cs-attach-nocheck", &nocheck, sizeof(nocheck)) && nocheck == 1;
if (!attach_nocheck) {
    KONA_BOTH("kona cs: cache blob add FAIL %s err=%d; not attaching without policy\n", path, error);
    goto out;
}
KONA_BOTH("kona cs: cache blob add FAIL %s err=%d; diagnostic attach-nocheck\n", path, error);
```

- 正式路径：打印错误并保持 attach 失败，不再调用 `kona_cs_attach_nocheck()`。
- 诊断路径：只有 `kona-cs-attach-nocheck=1` 才走原来的绕过。
- `ubc_subr.c` 里该函数的注释改为“diagnostic only”（补丁第 284-288 行）；系列注释同步（`patches/xnu/series:89-93`）。
- 两个内核都包含 `not attaching without policy` 字符串（实测 `strings | grep -c` = 1/1），说明门控代码已编译进正式内核。

---

## 5. P0：4 KiB 清单的 PGZ 对齐项（结论：8796 不适用）

审计 A4 要求给出“为什么可以没有 / 或补回”。结论是**不适用，不需要补回**，证据：

1. 纯净 xnu-8796.121.2 有 PGZ 机制但没有 `zone_id_require_aligned`：
   - `pgz_slots` TUNABLE：`out/.../tree/refer/xnu/osfmk/kern/zalloc.c:717`
   - `__pgz_decode` / `__pgz_decode_allow_invalid`：同文件 `:5296` / `:5320`
   - `zone_id_require_aligned` 在纯净树内不存在（全树 grep 只命中我们自己的探针补丁）。
2. 8796 的释放校验路径已经先解保护再取页内偏移：`__zcache_mark_invalid` 在 `CONFIG_PROB_GZALLOC` 下调用 `pgz_unprotect(elem, ...)`，随后才计算 `offs = (elem & PAGE_MASK) - zone_elem_inner_offs(zone)`（`refer/xnu/osfmk/kern/zalloc.c:5809-5829`）。文档补丁要修的“未解码地址直接做页掩码”在 8796 没有对应入口。
3. 替代探针 `offline-pgz-alignment-probe` 默认不编译：`patches/xnu/offline-pgz-alignment-probe.patch:8` 用 `#if (DEVELOPMENT || DEBUG) && defined(XNU_ZONE_PGZ_ALIGNMENT_PROBE)`，开关默认 0（`scripts/build-xnu-4k-baseline.sh:602-607`），且它引用的 `zone_id_require_aligned` 在 8796 无定义——即使打开也无法编译，必须先回移 10063 的 helper。因此它不是有效替代，只是死代码。

已在 `profiles/arch/arm64/patches/xnu-8796/series:70-77` 把丢弃理由写清，并在 `porting.toml:365` 记录。建议后续把该 probe 从序列移除或标成 10063-only（未在本轮改动，避免扩大补丁面）。

---

## 6. P1：记录与证据

| 审计项 | 改前 | 改后 | 证据 |
| --- | --- | --- | --- |
| B1 `boot-progress` 三处称惰性 | `board.toml:137-140`、`PAYLOAD-INPUTS.md:80-83`、`porting.toml:36` | 三处都改为“已生效（zzz-boot-progress.patch 在序列、解析点在补丁 714/724）”，并区分正式 `=1` 与诊断 `=2` | `board.toml:134-158`、`PAYLOAD-INPUTS.md:75-89`、`porting.toml:36` |
| B3 XNU 版本陈旧 | 设备摘要/finding 写 `xnu-10063.141.1 / Darwin 23.6.0` | 改为 `xnu-8796.121.2 / Darwin 22.5.0`（与 `board.toml`、`profile.toml:13-15` 一致） | `porting.toml:7`、`:20` |
| B3 根卷 UUID 陈旧 | `porting.toml:159`、`PAYLOAD-INPUTS.md:26` 写 `95b5ac16-...` | 改为 `97a3eb1a-5218-4936-bc85-9574ec2c8cc9`，并说明旧值是同一容器内 checksum 无效的 APSB 片段 | `porting.toml:159`、`PAYLOAD-INPUTS.md:26-31` |
| B3 kernel_args 项数/内容 | 记录只列 7 项、且是旧集合 | 记录正式 10 项与诊断 6 项两份清单，含 `pmgr=2` 的必需性说明 | `porting.toml:350-351`、`PAYLOAD-INPUTS.md:75-89`、`board.toml:159` |
| B3 area 数 | completion 写 13 areas | 改为 14（checker 实测 14） | `porting.toml:42`；checker 输出 |
| B3 storage 组件/路径 | `components = []`、`paths = drivers/ShengUfs` | `components = ["KonaUfs","VerifiedRoot","VirtioMmioBlock"]`、`paths = drivers/KonaUfs`（组件覆盖检查由 checker 强制） | `porting.toml:151-152` |
| B5 无 host/device 证据 | 24 条证据全是 `kind="source"`、0 revision | 新增 2 条 `kind="host"`，带完整 40 字符 revision、命令、哈希结果 | `porting.toml:374-375` |
| B7 prelink 记录陈旧 | 55,611,392 B / `aa04059e...` | 改为本次正式构建 55,877,632 B / `6d81256f...`，并写明预链接不可位复现、诊断模式记录 | `PRELINK-RECORD.md:79-95`、`:105` |
| B8 补丁归属 | 诊断补丁散在设备仓 | 保持设备仓（本轮不迁移，避免扩大改动面），但把“仅诊断”写进系列注释与 porting.toml | `patches/xnu/series:11-15,89-93`、`porting.toml:363` |
| C1 `build-tag` 过期 | `build-tag=boot-ufs` | 正式 `build-tag=in2020`，诊断 `build-tag=diag` | `board.toml:159`、`diagnostic.toml:26` |
| C2 文档 schema 缺 key | `system_volume_auth_blob` / `panic_log_region` 未记录 | 在 `porting.toml` 的诊断/打包 findings 记录其来源与哈希缺口（官方 schema 未补，属上游文档项） | `porting.toml:363`、`:326` |
| C4 UFS 归档映射文档漂移 | 文档写 `build/sheng-ufs/libShengUfs.a` | 记录本板用组件 `KonaUfs`；未改上游文档 | 审计报告 §2.2.3 |
| C5 SMMU 路径未声明 | 未说明 4 KiB SMMU kit 与本板 takeover 的差异 | 在 `porting.toml` storage 组件/路径与 limits 中声明 KonaUfs 负责 SMMU takeover | `porting.toml:151-152` |
| 输出目录缺 `boot/`、`package/` | 审计 B4 | 在 packaging findings 与 diagnostics limits 写明产物真实位置（`/opt/in2020/boot/`、`/opt/in2020/uefi-build/`），不伪造目录 | `porting.toml:326`、limits |

校验：`python3 scripts/porting-record.py check --device /opt/in2020/UniXNU-instantnoodlep` → `instantnoodlep: 14 structured areas checked`（先前失败的三处证据路径也一并修正：usb-debug 的绝对路径引用、缺失的 `drivers/QcomXnuUsbDebug/soc/Sm8250.h`）。

---

## 7. 本地验证（未上机）

### 7.1 全量补丁在全新 clone 应用

命令（脚本只读，不写仓库/构建输出）：

```sh
python3 work/series-check.py
```

输出：

```
fresh clone c54f35ca7679: 81 patches applied cleanly
first /opt/UniXNU/profiles/arch/arm64/patches/xnu-8796/extra/toolchain-clang-trivial-auto-var-init.patch
last  /opt/in2020/UniXNU-instantnoodlep/patches/xnu/zzz-plookup-trace.patch
```

序列来自构建输出的 `xnu-inputs.json`（81 条，含 sha256），与本次 `build kernel` 实际准备的树一致。第 81 条是工作树里未提交的 `zzz-plookup-trace.patch`（并行工作的 ufs39 诊断补丁，本轮未改动其内容）。

### 7.2 正式构建

```sh
JOBS=6 UNIXNU_UNIQUE_CHIP_ID=<seed-8-hex> /opt/in2020/build-lock.sh /opt/UniXNU kernel \
  -D /opt/in2020/UniXNU-instantnoodlep --os ios-16.5-20F66
# payload 同上，加 --uefi /opt/in2020/uefi-instantnoodlep
#   --trust-cache /opt/UniXNU/out/ipsw/20F66/096-04088-077.dmg.trustcache
#   --data-ramdisk /opt/in2020/payload/data.dbr
```

结果（`/opt/in2020/tmp/remediation/formal/`）：

```
kernel.macho  55,877,632 B  sha256 6d81256f71e7fe6bff58a7fcc078997406f6cccb6d67c7a5cff5090ab911210e
payload.img   128 MiB       sha256 0892a93948a53f7a1a7d28be0497aaf92b88c65461ab2990b8b524fd862b340f
.config       sha256 d4fa77e4394cf214f4baa92a8e34c58454c0a7c026f14026846ab0c1d6a5fb8b
kernel_args   -v debug=0x14e boot-progress=1 -no_slto_panic kextlog=0xfff native-ufs-root=1
              pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 build-tag=in2020
kernel.json   diagnostic_amfi=false, prelink_inputs.patches=[]
```

### 7.3 诊断构建

```sh
UNIXNU_DIAGNOSTIC_AMFI=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=<seed-8-hex> \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel payload -D /opt/in2020/UniXNU-instantnoodlep \
  --os ios-16.5-20F66 --config /opt/in2020/UniXNU-instantnoodlep/configs/diagnostic.toml \
  --uefi /opt/in2020/uefi-instantnoodlep \
  --trust-cache /opt/UniXNU/out/ipsw/20F66/096-04088-077.dmg.trustcache \
  --data-ramdisk /opt/in2020/payload/data.dbr
```

结果（`/opt/in2020/tmp/remediation/diagnostic/`）：

```
kernel.macho  sha256 bb88552f4b650bdea43c2bc0b8d63e6e925bddbbddca35c0f4bcbb0a283c9a49
payload.img   sha256 2e5e4a8f85c329b7ba01dff5bc67a1f4904a2cb4bf5649cda9d52ab19f860815
kernel_args   boot-progress=2 build-tag=diag amfi_get_out_of_my_way=1 kona-allow-unverified=1
              kona-cs-attach-nocheck=1 cs_debug=1 -v debug=0x14e -no_slto_panic kextlog=0xfff
              native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
kernel.json   diagnostic_amfi=true, prelink_inputs.patches=[scripts/patch-amfi-skip-init.py]
prelink.log   contains the patch line: 0x1a24914: 0x9400634b -> 0x17ffffd6
```

### 7.4 正式 vs 诊断差异（实测）

| 项 | 正式 | 诊断 | 结论 |
| --- | --- | --- | --- |
| `.config` | `d4fa77e4…` | `d4fa77e4…` | **完全相同**（无 CONFIG 漂移；AMFI 是构建开关而非 defconfig 键） |
| 内核 AMFI 站点 `0x1a24914` | `0x9400634b` | `0x17ffffd6` | 只有诊断内核跳过 AMFI init |
| `unixnu.toml` `args` | 10 项，无安全诊断 | 16 项，含 6 个诊断项 | 正式负载不带诊断参数 |
| trust cache / data seed / ADT | `df0f60fd…` / `58456fb4…` / 208 B auth blob | 同左 | 两套构建输入一致 |

### 7.5 记录检查

```
$ python3 scripts/porting-record.py check --device /opt/in2020/UniXNU-instantnoodlep
instantnoodlep: 14 structured areas checked
```

### 7.6 过程中遇到并修正的两个问题（如实记录）

1. 第一次正式 `build kernel` 在 `component-KonaUfs` 归档步骤被 clang-24 前端崩溃（`clang frontend command failed due to signal`，`logs/component-KonaUfs.log`）。同一命令重试即通过，属工具链瞬时崩溃（当时宿主 11 GiB 内存、swap 已用 2.2 GiB），与本次补丁无关。
2. 第一次正式 `build payload` 被 `check_native_root` 拒绝：`native UFS root boot needs exactly one pmgr=2`。这推翻了审计里“pmgr=2 惰性”的判断——已把 `pmgr=2` 放回正式参数，并在 `porting.toml:350` 记录 guard 与 `_sheng_pmgr_run` 证据。另：payload 需要 `--uefi /opt/in2020/uefi-instantnoodlep` 提供 panic screen 字体（`--uefi` 未写入 board.toml，属本地构建输入）。

---

## 8. 改动清单

核心仓（`/opt/UniXNU`，未提交）：

| 文件 | 改动 |
| --- | --- |
| `scripts/unixnu/kernel.py` | 新增 diagnostic_patches 求值、prelink key 计入 `diagnostic_amfi`（`:389-411`） |
| `profiles/os/ios-16.5-20F66/profile.toml` | `patches=[]` + `diagnostic_patches=[...]` 与注释（`:84-89`） |
| `profiles/arch/arm64/patches/xnu-8796/series` | PGZ 丢弃理由补充证据（`:70-77`） |

设备仓（`/opt/in2020/UniXNU-instantnoodlep`，未提交）：

| 文件 | 改动 |
| --- | --- |
| `board.toml` | 正式参数 10 项（`:159`）+ 参数说明（`:134-158`） |
| `configs/diagnostic.toml` | 新增诊断 overlay（`:24-31`） |
| `patches/xnu/zzz-rootauth-bypass.patch` | 只由 `kona-allow-unverified=1` 降级（`:19-20`） |
| `patches/xnu/zzz-map-track.patch` | attach-nocheck 门控；正式保持失败（`:225-238`、`:284-288`） |
| `patches/xnu/series` | 两个补丁的注释同步（`:11-15`、`:89-93`） |
| `porting.toml` | 版本/UUID/参数/组件/14 areas/输出布局/安全边界/PGZ/host 证据（`:7,20,42,151-159,326,350-375`） |
| `os-profiles/ios-16.5-20F66/PAYLOAD-INPUTS.md` | 正式参数、UUID、boot-progress 更正（`:26-31,75-89`） |
| `os-profiles/ios-16.5-20F66/PRELINK-RECORD.md` | 本次正式产物与诊断模式记录（`:79-105`） |

审计产物（非仓库）：

- `/opt/in2020/docs-audit/remediation.md`（本文件）
- `/opt/in2020/tmp/remediation/{formal,diagnostic}/`（两次构建的快照：kernel.macho、kernel.json、payload.json/img、unixnu.toml、.config、prelink.log、summary.json、hashes.txt）

---

## 9. 未做/遗留

1. **未上机、未构建 bootimg**：正式镜像在当前无 iBoot 签名 root hash 的安装上会在 rootauth 处 panic（要求行为）；要验证正式镜像必须等真实 root hash/auth blob 链路，之后删除诊断 overlay 与 `UNIXNU_DIAGNOSTIC_AMFI`。注意 `out/` 里最后一次构建是**诊断模式**（AMFI 已打补丁）；正式产物快照在 `/opt/in2020/tmp/remediation/formal/`，要正式镜像请重跑 7.2 的正式命令（不要带 `--config`/`UNIXNU_DIAGNOSTIC_AMFI`）。
2. **UFS/dyld 主线未改**：本轮对内核补丁的改动只有两处诊断门控（无参数时行为见第 3、4 节），没有碰 UFS 读路径、dyld/shared region、launchd 逻辑。
3. **预链接不可位复现**：同一正式输入连续构建得到不同 kernel.macho 哈希（`f3de3ece…` → `6d81256f…`），原生链接/归档输入每次重建都会变；`PRELINK-RECORD.md` 已标注“哈希只标识一次构建”。审计 B6 的 `runtime_qualified=false` 等旗标仍在，属未解决的预链接资格问题。
4. **补丁归属（B8）**：诊断补丁仍在设备仓，未迁移到 arch/os series；本轮只加了注释与记录，迁移应另开改动并整体重跑序列。
5. **文档上游**：`reference/configuration.md` 仍缺 `system_volume_auth_blob` / `panic_log_region` 两个 schema 键；`build-kernel.md:98` 的 `XNU_NATIVE_UFS` 归档映射仍指向 `sheng-ufs`；`pgz-aligned-validation` 在 10063 文档中仍会被误读为 8796 需要。这些属 UniXNU 文档仓，未改。
6. **提交范围**：整改内容在 `audit/item14-diagnostic-split` 分支提交（见第 10 节）；工作树里属于并行工作的 `components.toml`、`drivers/VirtioMmioBlock`、`offline-owner-systemos-mount.patch`、`ios-16.5-20F66-8796/profile.toml`、`build-virtio-mmio-bindings.py` 等没有进入本提交。设备仓分支必须带上工作树既有的 `patches/xnu/zzz-plookup-trace.patch`（ufs39 诊断），否则 `patches/xnu/series` 引用一个不存在的文件。

---

## 10. 远端提交与验证方式

### 10.1 远端分支

| 仓库 | 远端 | 分支 | 内容 |
| --- | --- | --- | --- |
| 设备仓 | https://github.com/zhangp996/UniXNU-instantnoodlep | `audit/item14-diagnostic-split` | `board.toml`、`configs/diagnostic.toml`、`patches/xnu/series`、两个门控补丁、`porting.toml`、`PAYLOAD-INPUTS.md`、`PRELINK-RECORD.md`、`docs-audit/remediation.md` |
| 核心仓 | https://github.com/zhangp996/UniXNU | `audit/item14-diagnostic-split` | `scripts/unixnu/kernel.py` 的 `diagnostic_patches` 支持、OS profile 的 `patches`/`diagnostic_patches`、arch series 的 PGZ 证据注释 |

设备仓分支基于本地 bring-up 主线（`61023c1`，含 origin/main 尚未包含的 bring-up 与诊断补丁），核心仓分支基于本地 `main`（`ae3a69d`）。**只有两个仓库取同一分支名，`UNIXNU_DIAGNOSTIC_AMFI=1` 才会真正把 AMFI 跳过补丁加入预链接**；只取设备仓时该开关是空操作。

### 10.2 远端提交

整改内容提交（2026-12-11，推送成功，远端 ref 与本地一致）：

| 仓库 | commit | 远端分支 | 核对 |
| --- | --- | --- | --- |
| 设备仓 | `cc24e449287bb97dbfde5df3259de93627293ea8` | `audit/item14-diagnostic-split` | `git ls-remote … refs/heads/audit/item14-diagnostic-split` 返回同一 sha |
| 核心仓 | `8dfbd226313a52c96866d9e8406080ba967fc8f2` | `audit/item14-diagnostic-split` | 同上，返回同一 sha |

远端可读性核对（2026-12-11 实测）：

```
$ git ls-remote --heads https://github.com/zhangp996/UniXNU-instantnoodlep.git audit/item14-diagnostic-split
cc24e449287bb97dbfde5df3259de93627293ea8	refs/heads/audit/item14-diagnostic-split

$ git ls-remote --heads https://github.com/zhangp996/UniXNU.git audit/item14-diagnostic-split
8dfbd226313a52c96866d9e8406080ba967fc8f2	refs/heads/audit/item14-diagnostic-split
```

本文件在推送后补充了本节（以及把两个第一次提交的哈希写进来），因此设备仓分支 HEAD 会比 `cc24e44` 多一个仅文档的提交；以 `git ls-remote` 的当前 HEAD 为准，代码内容仍以 `cc24e44` 为准。核心仓分支没有后续提交。

设备仓分支基于本地 bring-up 主线（`61023c1`，51 个提交不在 origin/main），核心仓分支基于本地 `main`（`ae3a69d`）；合并到 `origin/main` 或 `feat/pmgr-nub` 时需要按该分支的补丁集做 rebase（`feat/pmgr-nub` 只保留 10 条补丁，诊断补丁已被移除）。

### 10.3 复现命令

私有仓需要先认证（`gh auth login` 或把 token 交给 git credential helper）。

```sh
# 1. 取两个仓库的同一分支
git clone https://github.com/zhangp996/UniXNU-instantnoodlep.git
git clone https://github.com/zhangp996/UniXNU.git
git -C UniXNU-instantnoodlep checkout audit/item14-diagnostic-split
git -C UniXNU checkout audit/item14-diagnostic-split

# 2. 全量补丁在全新 clone 应用（只读检查；顺序与 sha 来自
#    out/instantnoodlep/ios-16.5-20F66/instantnoodlep/xnu-inputs.json，81 条）
python3 - <<'PY'
import json, subprocess, tempfile
from pathlib import Path
out = Path('UniXNU/out/instantnoodlep/ios-16.5-20F66/instantnoodlep')
record = json.loads((out / 'xnu-inputs.json').read_text())
work = Path(tempfile.mkdtemp()) / 'xnu'
subprocess.run(['git', 'clone', '--quiet', '--shared', '--no-checkout',
                str(out / 'tree/refer/xnu'), str(work)], check=True)
subprocess.run(['git', 'checkout', '--quiet', '--detach', record['commit']], cwd=work, check=True)
for item in record['patches']:
    subprocess.run(['git', 'apply', item['path']], cwd=work, check=True)
print(len(record['patches']), 'patches applied cleanly')
PY

# 3. 正式构建（无 --config、无 UNIXNU_DIAGNOSTIC_AMFI）
JOBS=6 UNIXNU_UNIQUE_CHIP_ID=<seed-8-hex> /opt/in2020/build-lock.sh /path/to/UniXNU kernel \
  -D /path/to/UniXNU-instantnoodlep --os ios-16.5-20F66
JOBS=6 UNIXNU_UNIQUE_CHIP_ID=<seed-8-hex> /opt/in2020/build-lock.sh /path/to/UniXNU payload \
  -D /path/to/UniXNU-instantnoodlep --os ios-16.5-20F66 \
  --uefi /path/to/uefi-instantnoodlep \
  --trust-cache /path/to/096-04088-077.dmg.trustcache \
  --data-ramdisk /path/to/data.dbr

# 4. 诊断构建（同一份源码，只切换开关与 overlay）
UNIXNU_DIAGNOSTIC_AMFI=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=<seed-8-hex> \
  /opt/in2020/build-lock.sh /path/to/UniXNU kernel payload \
  -D /path/to/UniXNU-instantnoodlep --os ios-16.5-20F66 \
  --config /path/to/UniXNU-instantnoodlep/configs/diagnostic.toml \
  --uefi /path/to/uefi-instantnoodlep \
  --trust-cache /path/to/096-04088-077.dmg.trustcache \
  --data-ramdisk /path/to/data.dbr

# 5. 核对预期结果：正式负载 args 10 项且不含诊断开关；诊断负载含 6 项诊断开关；
#    两次 .config 相同；AMFI 站点见下表；记录检查通过。
jq -r .kernel_args UniXNU/out/instantnoodlep/ios-16.5-20F66/instantnoodlep/payload/payload.json
python3 UniXNU/scripts/porting-record.py check --device UniXNU-instantnoodlep
```

预期结果（2026-12-11 实测）：

| 检查 | 正式 | 诊断 |
| --- | --- | --- |
| `payload.json.kernel_args` | 10 项，不含 `amfi_get_out_of_my_way`/`kona-allow-unverified`/`kona-cs-attach-nocheck`/`cs_debug` | 16 项，含上述 6 个诊断项（`boot-progress=2`、`build-tag=diag`、`amfi_get_out_of_my_way=1`、`kona-allow-unverified=1`、`kona-cs-attach-nocheck=1`、`cs_debug=1`） |
| `.config` sha256 | `d4fa77e4394cf214f4baa92a8e34c58454c0a7c026f14026846ab0c1d6a5fb8b` | 同左 |
| AMFI 站点 `0x1a24914` | `0x9400634b`（原始 `bl`） | `0x17ffffd6`（`b` epilogue） |
| 实测产物 | kernel `6d81256f…`、payload `0892a939…` | kernel `bb88552f…`、payload `2e5e4a8f…` |
| `porting-record.py check` | `instantnoodlep: 14 structured areas checked` | 同左 |

预链接产物不是位复现的（同一正式输入连续构建得到不同 kernel 哈希），所以上表的 kernel/payload 哈希只对应 2026-12-11 的那两次构建；复现时应以 `.config` 哈希、AMFI 站点字节、args 集合为准。

### 10.4 关键文件 sha256（提交内容）

| 文件 | sha256 |
| --- | --- |
| 设备 `board.toml` | `439bfc1d869160ff7e7df0417dd1277bf4654f2c2df3f6b679b799ecdb40ac02` |
| 设备 `configs/diagnostic.toml` | `da90a724d481c1e917d247a6825e41392a19785b9f62afdba90a7fbb59af15b7` |
| 设备 `patches/xnu/zzz-rootauth-bypass.patch` | `92dcc9114fac88726c8b01d241ae98d084ea5e0d640dc6d9718e0ca231419b28` |
| 设备 `patches/xnu/zzz-map-track.patch` | `32a5ad12b9103a5e857809c9760cae1e3412288d871ab9549ae4336a5a887dbf` |
| 设备 `patches/xnu/series` | `9ad4f011e0284436f71e1156e14bfa333e90012909de135ee55292eb2f32b702` |
| 设备 `porting.toml` | `01de589b45761404031885e7ef844241914979d6bbfe39570dad144471f91825` |
| 设备 `os-profiles/.../PAYLOAD-INPUTS.md` | `c05a783c44c789276d96cf60956505ba89a58764e4e91173178b4446fcf96977` |
| 设备 `os-profiles/.../PRELINK-RECORD.md` | `ca602461e3acff23796f164372743e16d5fcaad5accabbd7617ed7fc5d50fae1` |
| 核心 `scripts/unixnu/kernel.py` | `cb04f5b2537aa695be8d1c2633971fab000c3d24adc708b32009d55c7d4a5a3d` |
| 核心 `profiles/os/ios-16.5-20F66/profile.toml` | `86201387deb2fafb9ee7c3ba421574c06a19a66f45cd43d052fba2c67600ed25` |
| 核心 `profiles/arch/arm64/patches/xnu-8796/series` | `64120d90f7cedad79b71da9e979f1e945f2028c51908cd513c83ecea1a1356ca` |

### 10.5 说明

- `scripts/wsl-push-*.sh` 在本机不存在（`/opt`、workspace、token 目录、两个仓库的 git 历史与所有本地分支都没有该文件），本次按任务给出的 `token-old.txt` 直接推送：`git push https://x-access-token:$TOKEN@github.com/<repo>.git HEAD:refs/heads/audit/item14-diagnostic-split`。
- 设备仓分支包含工作树既有的未提交 `patches/xnu/zzz-plookup-trace.patch`（并行 ufs39 诊断，`patches/xnu/series` 已引用它）；它不属于本整改，但缺了它分支不可构建。

---

## 11. 合入 main 的方式与远端 sha

- 基准：设备仓 `origin/main` = `e41945f05aa7b738475de869b38ff0983c216bc2`；核心仓 `origin/main` = `30e1655f9260b33614f93b706b0b9755b2dc635c`。
- 分支：两个仓库均为 `audit/item14-clean`，从上述 `origin/main` 拉出，采用本地 main 直接推进并 push（fast-forward）；若远端 main 已被他人推进则改为 merge 后 push。
- **合入内容（生产侧）**：
  - 设备 `board.toml`：10 项正式参数（`-v debug=0x14e boot-progress=1 -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 build-tag=in2020`）与注释。
  - 设备 `configs/diagnostic.toml`（新增）：`boot-progress=2 build-tag=diag amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1`，只能通过 `--config` 叠加。
  - 核心 `scripts/unixnu/kernel.py`：`[kernel.prelink] diagnostic_patches` 只在 `UNIXNU_DIAGNOSTIC_AMFI=1` 时加入，`diagnostic_amfi` 计入 prelink key。
  - 核心 `profiles/os/ios-16.5-20F66/profile.toml`：`"patches" = []`，AMFI 跳过补丁移入 `"diagnostic_patches"`。
  - 设备 `porting.toml`、`os-profiles/ios-16.5-20F66/PAYLOAD-INPUTS.md`：正式/诊断参数清单、`xnu-8796.121.2`、根卷 UUID `97a3eb1a-…`、安全边界、PGZ 结论、输出布局说明。
  - 本文件 `docs-audit/remediation.md`。
- **未合入内容（按决定保留在 bring-up 分支）**：
  - 所有 `zzz-*` 补丁：`zzz-rootauth-bypass`、`zzz-map-track`（`kona_cs_attach_nocheck`）、`zzz-cs-prepare`、`zzz-cs-alive`、`zzz-plookup-trace` 及 ufs3x 系列诊断。
  - `scripts/build-virtio-mmio-bindings.py` 的 KonaUfs 支持（bring-up `69d9601`）、`scripts/audit-storage-interface-static.py` 与 `build/storage-abi/interface-audit.json`。
  - `patches/xnu/sheng-platform-power.patch`、`CONFIG_XNU_SHENG_PMGR`/`_sheng_pmgr_run`（`feat/pmgr-nub`）。
  - `PRELINK-RECORD.md` 的本次构建哈希更新（main 不构建，更新它会是伪造证据）。
- 远端提交（内容提交，2026-12-11 已推送；main 为 fast-forward）：

| 仓库 | 分支 | 内容 commit | main fast-forward |
| --- | --- | --- | --- |
| 设备仓 `zhangp996/UniXNU-instantnoodlep` | `audit/item14-clean` | `5406c9d9181da82fb06f0e8fc9aa22ac5bf6e069` | `e41945f..5406c9d` |
| 核心仓 `zhangp996/UniXNU` | `audit/item14-clean` | `d1b0128f764122b2156455c347ec9455d6ebb402` | `30e1655..d1b0128` |

- 远端可读性（内容提交推送后实测；本节文档提交会把设备仓 main 再推进一个仅文档提交，最终 HEAD 以 `git ls-remote` 为准）：

```
$ git ls-remote https://github.com/zhangp996/UniXNU-instantnoodlep.git refs/heads/main
5406c9d9181da82fb06f0e8fc9aa22ac5bf6e069	refs/heads/main
$ git ls-remote https://github.com/zhangp996/UniXNU.git refs/heads/main
d1b0128f764122b2156455c347ec9455d6ebb402	refs/heads/main
```

- 合并方式：两次都是本地 main 直接推进并 push 的 fast-forward（`e41945f..5406c9d`、`30e1655..d1b0128`），没有强推，也没有 merge commit。

## 12. main 可构建性的当前状态与解锁条件

**事实：`origin/main` 目前不能完成 `build kernel` + `build payload`。** 这不是本次生产侧改动引入的，而是 main 上缺少 UFS/PMGR 主线的构建管线。2026-12-11 在 `audit/item14-clean` 上实测：

1. `build kernel` 首先在 `component-KonaUfs` 之后的归档步骤失败：`build-virtio-mmio-bindings.py --component KonaUfs` 在 main 的核心仓脚本里不是合法 choice；随后链接报 `__ZTV20IOBlockStorageDevice` 等未定义（缺少 KonaUfs 的 IOStorageFamily 绑定归档）。
2. 补上 KonaUfs bindings 支持后，绑定脚本需要 `build/storage-abi/interface-audit.json`；main 没有该产物，其生成器 `scripts/audit-storage-interface-static.py` 在 `/opt/UniXNU` 工作树里仍是**未跟踪文件**（不在任何分支），共享 out 树里的 artifact 是历史手工生成物。
3. 上述两样在本地注入后 `build kernel` 成功链接并预链接（正式参数、无 AMFI 跳过：kernel sha256 `7d789dd8b17695b80565bc97a3bbfcdcc26217dd2630e17c146787aa0f30baf4`），但 `build payload` 被 `scripts/unixnu/payload.py` 的 `check_native_root` 拒绝：`the native UFS root kernel lacks the linked sheng PMGR integration`——main 的 arch series 没有 `sheng-platform-power.patch`，defconfig 未开 `CONFIG_XNU_SHENG_PMGR`，`_sheng_pmgr_run` 不存在（属 `feat/pmgr-nub` 的工作）。

**缺的三样与来源**：

| 缺口 | 来源/位置 | 性质 |
| --- | --- | --- |
| `build-virtio-mmio-bindings.py` 的 KonaUfs 支持 | bring-up 核心提交 `69d9601`（`scripts/build-virtio-mmio-bindings.py`，把 `KonaUfs` 映射到 `NativeUfsBlock` 并输出绑定 `original-bindings.S`） | 构建管线 |
| `scripts/audit-storage-interface-static.py` 与 `build/storage-abi/interface-audit.json` | `/opt/UniXNU/scripts/audit-storage-interface-static.py`（未跟踪，24 KB）；artifact 由该脚本从 pinned kernelcache 生成 | 构建输入/生成器 |
| `patches/xnu/sheng-platform-power.patch` + `CONFIG_XNU_SHENG_PMGR`/`_sheng_pmgr_run` | `feat/pmgr-nub`（PMGR 主线）；`NATIVE_UFS_ROOT` 的 payload 守卫强制要求该符号 | PMGR 主线 |

**解锁条件**：UFS 主线（KonaUfs + union + dyld）与 PMGR 主线按 PR 流程合入 main 后，main 才能独立完成 `build kernel`+`build payload`；届时以 `boot-ufs*` 的 bring-up 分支为验证基准，并把 main 的独立构建纳入 CI 门禁。

**明确边界**：`kona-allow-unverified` 门控的 rootauth 降级、`kona-cs-attach-nocheck` 门控的 CS attach 绕过都只存在于 bring-up 分支（`feat/pmgr-nub`/UFS 主线），**不在 main**；main 的正式参数不包含这些开关，也没有可供绕过的代码路径。

## 13. 后续待办（本次不做）

- 把“main 可独立构建（`build kernel` + `build payload`）”列为 UFS 主线与 PMGR 主线合并的验收条件之一；在 CI 中加一条从 `origin/main` 全新 clone 的构建任务，避免 main 再次长期不可构建。
- 合并前把 `scripts/audit-storage-interface-static.py` 纳入版本控制，并在内核步骤中自动生成 `build/storage-abi/interface-audit.json`（当前是历史手工产物）。
