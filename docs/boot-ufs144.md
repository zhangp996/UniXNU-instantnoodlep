# boot-ufs144：官方 AMFI 镜像恢复 `kona-skip-ignition=1`（Image4 ignition 未实现）

> `hardware_tested = true` — 已上机（2026-12-13，镜像 md5
> `de782b6cc6d60a45d19e3a30d817b860`）：panic=0、**boot task=44**（到
> `launchd_cache_loader`）、`cpus=8 avail=8 run=7`、官方 PMGRNub 生效、AMFI 无
> `"No PMGR?"`（未打一字补丁、未传 `amfi_get_out_of_my_way`）、backboardd(pid=55)
> 已 exec 且 t≈190 s 窗口内 SpringBoard 未退出；**上机判据全部通过**（§7.5）。
> 结论：**AMFI = 原版 + PMGRNub（官方 `XNU_SHENG_PMGR`）已达成**；Image4 ignition
> producer/dispatch 仍是已知未实现项，ufs144 用**登记过的诊断开关**
> `kona-skip-ignition=1` 让 pid1 越过 `security.mac.img4.ignition_blob` 的阻塞。

## 1. 为什么出 ufs144

ufs143 去掉了 `amfi_get_out_of_my_way=1`、`kona-skip-ignition=1` 和 AMFI 一字补丁，
只保留官方 PMGR 路线。实机结果（§2）证明 AMFI 这一项**成功**，但 `boot task=0`：
pid1 卡在 `sysctl security.mac.img4.ignition_blob`（看门狗行
`sysctl_mib=103.101.116.100`）。Image4 ignition producer/dispatch 是一条独立的、
更大的功能，不能靠继续删/加 AMFI 相关开关解决，因此 ufs144 只做一件事：
**把 `kona-skip-ignition=1` 加回来**，其余与 ufs143 完全一致。

## 2. ufs143 实机证据（2026-12-13）

| 项 | 结果 |
| --- | --- |
| panic | **0** |
| AMFI `"No PMGR?"` | **未出现**；AMFI ConfigurationSettings 走正常初始化（镜像 `0x4935914` 仍为原始 `0x9400634b`，没有一字补丁） |
| 官方 PMGRNub | **生效**：`pmgr2: published nub … (provider 0, read 0xffffffff)` / `AMFI: PMGRAON latched to: ffffffff` |
| 8 核 | `kona cpu: cpus=8 avail=8 run=7` |
| boot task | **0** |
| pid1 阻塞点 | sysctl `security.mac.img4.ignition_blob`（wd 行 `sysctl_mib=103.101.116.100`） |

**判定**：AMFI 的官方化（原版 AMFI + 官方 `XNU_SHENG_PMGR` 的 `ApplePMGRNub`）已达成，
ufs143 不再依赖 `patch-amfi-skip-init.py` / `amfi_get_out_of_my_way=1`。`boottask=0`
的原因是 Image4 ignition 未实现，与 AMFI/PMGR 无关。

## 3. 改动（相对 ufs143）

| 项 | 内容 |
| --- | --- |
| overlay | 新增 `configs/ufs144-sec.toml`：ufs143 的 5 项 overlay + `kona-skip-ignition=1` |
| 构建脚本 | 新增 `scripts/build-ufs144.sh`：锁 + `JOBS=6`；仍断言 AMFI 字为 `0x9400634b`（一字补丁不回来） |
| AMFI | 不变：`CONFIG_XNU_SHENG_PMGR=1`、`drivers/PMGRNub`、`patches/xnu/sheng-platform-power.patch`；`amfi_get_out_of_my_way=1` 仍不传、`patch-amfi-skip-init.py` 仍不执行 |
| 删除条件 | `kona-skip-ignition=1` = Image4 ignition producer/dispatch 实现并在实机验证后删除（已登记在 `porting.toml` [diagnostics]） |

## 4. 参数表（payload.json，16 项 = 正式 10 + overlay 6）

| # | 参数 | 类别 |
| --- | --- | --- |
| 1 | `kona-allow-unverified=1` | 安全开关（保留到 VerifiedRoot） |
| 2 | `kona-cs-attach-nocheck=1` | 安全开关（保留到 VerifiedRoot） |
| 3 | `cs_debug=1` | 安全开关（保留到 VerifiedRoot） |
| 4 | `kona-publish-reverse=1` | 板级/顺序开关（保留到 VerifiedRoot） |
| 5 | `kona-skip-ignition=1` | **当前必须**的 Image4 ignition 诊断开关（pid1 阻塞点） |
| 6 | `serial=3` | 串口控制台设备（OUTPUT\|INPUT） |
| 7 | `-v` | 正式 |
| 8 | `debug=0x14e` | 正式 |
| 9 | `boot-progress=1` | 正式 |
| 10 | `-no_slto_panic` | 正式 |
| 11 | `kextlog=0xfff` | 正式 |
| 12 | `native-ufs-root=1` | 正式 |
| 13 | `pmgr=2` | 正式（payload 守卫：恰好一个，内核导出 `_sheng_pmgr_run`） |
| 14 | `qcom-usb-debug=1` | 正式（组件） |
| 15 | `smp=1` | 正式 |
| 16 | `armcpu-spi-ipi=1` | 正式 |

`kona-skip-ignition=1` 由 `patches/xnu/zzz-ufs48-ignition-owner.patch` 里的
`PE_parse_boot_argn` 解析，只把 pid1 对 `security.mac.img4.ignition_blob` 的 sysctl
查询短路成 `ENOENT`；它不改变 AMFI/PMGR，也不进入正式参数集。

## 5. 离线验证（构建产物）

| 检查 | 结果 |
| --- | --- |
| provider 归档 | `build/sheng-platform-power/libShengPlatformPower.a`，成员 `PMGRNub.o` |
| 内核强符号 | `llvm-nm --defined-only kernel.macho` → `_sheng_pmgr_run` 为 `S` @ `0xfffffff007a4572c` |
| 链接调用点 | `_bsd_init` @ `0xfffffff0076f582c`，`0xfffffff0076f5f7c: 940d3dec bl 0xfffffff007a4572c <_sheng_pmgr_run>` |
| AMFI 未打补丁 | dry-run 输出 `0x1adc914: 0x9400634b -> 0x17ffffd6`；镜像实际字 **`0x9400634b`** |
| payload 参数 | `payload.json` 为上文 16 项，`amfi_get_out_of_my_way` 不在其中 |
| payload 守卫 | `payload` exit 0（`native-ufs-root=1`、恰好一个 `pmgr=2`、强 `_sheng_pmgr_run`） |

## 6. 产物与四个 md5

| 产物 | 大小 | md5 | sha256 |
| --- | --- | --- | --- |
| `out-ufs52y/…/kernel/kernel.macho`（未打 AMFI 补丁） | 56,635,392 B | `921abb2f1aafa6b3d00744e6b3c9df8d` | `0ca2f9d437bde4c445cbb3cbf4bdade4b124e7a3f5e0b5060bb7bb2fec7b7ecb` |
| `out-ufs52y/…/payload/payload.img` | 134,217,728 B | `d886de6c1c06b77ea0424f8a5bfda8ba` | — |
| `/opt/in2020/boot/boot-ufs144.img` | 139,321,344 B | `de782b6cc6d60a45d19e3a30d817b860` | — |
| UEFI FD（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` | — |

`payload.json` 的 `kernel_sha256` = `0ca2f9d4…`（与 kernel.macho 一致），
`payload_kernel_sha256` = `488b12c2…`（payload FAT 内嵌副本，是
`patch-xnu-entry-probe.py --panic-screen --no-reset` 之后的 sha256）。

干净树证据：构建前后 `git -C /opt/in2020/ufs52b-dev status --porcelain` 为空
（本轮改动全部提交，`.build-ufs144-*.log` 被 `.gitignore` 覆盖）。

## 7. 上机判据（已全部通过，实测见 §7.5）

1. panic=0，且日志**没有** `AMFI: No PMGR?`（`@<fffffff0040619c4>:152`）。
2. 官方 AMFI 路径生效：`pmgr2: published nub …`、`AMFI: PMGRAON latched to: ffffffff`、
   `AMFI: finished: …`。
3. **boot task 出现并推进（`boottask` 非 0）**，不再停在 pid1 的
   `security.mac.img4.ignition_blob` sysctl。
4. 8 核：`kona cpu: cpus=8 avail=8 run=7`；`kona bootargs` 含 `smp=1 armcpu-spi-ipi=1`。
5. 用户态正常：launchd/backboardd 进入用户态，无 rootauth/AMFI panic。
6. 若仍停在 ignition 或其它 sysctl：记录最后一条 wd 行（`sysctl_mib`）、`pmgr2:`
   日志与完整参数表；ignition 功能本身按 Image4 producer/dispatch 单独立项，
   不回退 AMFI 一字补丁。

## 7.5 实机结果（ufs144，2026-12-13，已通过）

镜像：`/opt/in2020/boot/boot-ufs144.img`，md5 `de782b6cc6d60a45d19e3a30d817b860`。

| 判据 | 实机结果 | 结论 |
| --- | --- | --- |
| 1. panic=0 | panic 计数 **0** | 通过 |
| 2. AMFI 无 `"No PMGR?"` 且官方路径生效 | 串口有 `pmgr2: enter` / `nub meta` / `pmgr meta` / `nub allocated` / `fake provider`；AMFI **没有** `"No PMGR?"`；镜像未打 `patch-amfi-skip-init`；`amfi_get_out_of_my_way` 不在参数中 | 通过 |
| 3. **boot task 出现并推进** | **boot task=44**，到 `launchd_cache_loader`（不再停在 pid1 的 ignition_blob sysctl） | 通过 |
| 4. 8 核 | `kona cpu: cpus=8 avail=8 run=7` | 通过 |
| 5. 用户态正常 | backboardd(pid=55) 已 exec；t≈190 s 窗口内 SpringBoard 未退出 | 通过 |

**结论**：`kona-skip-ignition=1` 恢复后，pid1 不再卡在
`security.mac.img4.ignition_blob`，boot task 从 ufs143 的 0 推进到 44；AMFI 仍由
原版 + 官方 PMGRNub 满足，与 ufs143 的判定一致。Image4 ignition 本身仍未实现，
该开关按 `porting.toml` [diagnostics] 登记保留，实现并验证后删除。

## 8. 风险与待办

- 未上机；`kona-skip-ignition=1` 是已知功能缺失下的诊断旁路，不进入正式参数集。
- Image4 ignition producer/dispatch 未实现：实现并验证后删除该开关（登记见
  `porting.toml` [diagnostics]）。
- 剩余安全开关（`kona-allow-unverified`/`kona-cs-attach-nocheck`/`cs_debug`）与
  `kona-publish-reverse`/`serial=3` 保持原状；`security_bypass=true` 不变，等
  VerifiedRoot 一起清。
- 官方 PMGR 结论：**AMFI = 原版 + PMGRNub（官方 `XNU_SHENG_PMGR`）已达成**；
  ignition 是另一条已知未实现项，用登记过的诊断开关。
