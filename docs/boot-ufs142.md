# boot-ufs142：ufs141 的 17 项参数 + AMFI ConfigurationSettings 跳过补丁

> `hardware_tested = true` — 已上机（2026-12-13，镜像 md5 `b0f92157d38f05b1ad0849bce2d866a1`）：
> panic=0、44 个 boot task（到 `launchd_cache_loader`）、`cpus=8 avail=8 run=7`、
> backboardd(pid=55) 在 t=120 仍存活；见“实机结果”。

## 目的

ufs141 实机：8 核全起（`kona cpu: cpus=8 avail=8 run=7`）、boot task 到
init-with-data-volume，但随后仍 panic `"AMFI: No PMGR?" @<fffffff0040619c4>:152`。

已定位：panic 来自 **AMFI ConfigurationSettings 初始化**，AMFI 的
`ConfigurationSettings.cpp:152` 在冷块里 tail-call 到 noreturn 助手
（`0xFFFFFFF004935914: bl 0xFFFFFFF00494E640`，原字 `0x9400634B`）。仓库里已有
`scripts/patch-amfi-skip-init.py`，把它改成跳回同一函数 epilogue 的
`b 0xFFFFFFF00493586C`（`0x17FFFFD6`），但 **`scripts/build-ufs141.sh` 没有调用它**，
所以 ufs141 是未打补丁的 AMFI。ufs142 与 ufs141 参数完全一致（17 项），只在
kernel 构建后执行该补丁。

**这是 bring-up 绕过，不是官方 PMGR 路线；** 官方替代方案见
`docs/amfi-official-audit.md`。

## 配方

`configs/ufs142-sec.toml` 与 `configs/ufs141-sec.toml` 完全相同（7 项 overlay，
加 ufs138 正式 10 项 = 17 项）。`scripts/build-ufs142.sh`：

```sh
cd /opt/UniXNU
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_DIAGNOSTIC_AMFI UNIXNU_UNIQUE_CHIP_ID JOBS
./unixnu build kernel -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --out /opt/in2020/out-ufs52y --config /opt/in2020/ufs52b-dev/configs/ufs142-sec.toml

# 新增：kernel 构建后打 AMFI 补丁（先 dry-run 校验原字，不匹配即中止）
KERNEL=/opt/in2020/out-ufs52y/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho
python3 scripts/patch-amfi-skip-init.py "$KERNEL" --dry-run
python3 scripts/patch-amfi-skip-init.py "$KERNEL"

./unixnu build payload -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --out /opt/in2020/out-ufs52y --config /opt/in2020/ufs52b-dev/configs/ufs142-sec.toml
python3 ./unixnu bootimg -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --out /opt/in2020/out-ufs52y --config /opt/in2020/ufs52b-dev/configs/ufs142-sec.toml \
  -o /opt/in2020/boot/boot-ufs142.img
```

`build-ufs142.sh` 在 dry-run 输出中强制要求 `-> 0x17ffffd6`，否则
`AMFI_DRYRUN_FAIL`/`AMFI_DRYRUN_UNEXPECTED` 中止，不会发布未打补丁的 AMFI。

## 参数表（payload.json 实测，17 项，与 ufs141 相同）

| # | 参数 | 类别 |
| --- | --- | --- |
| 1 | `amfi_get_out_of_my_way=1` | 诊断安全开关 |
| 2 | `kona-allow-unverified=1` | 诊断安全开关 |
| 3 | `kona-cs-attach-nocheck=1` | 诊断安全开关 |
| 4 | `cs_debug=1` | 诊断安全开关 |
| 5 | `kona-publish-reverse=1` | 当前必需的板级/顺序开关 |
| 6 | `kona-skip-ignition=1` | 当前必需的 AMFI/PMGR 路径开关 |
| 7 | `serial=3` | 串口控制台设备（OUTPUT\|INPUT） |
| 8 | `-v` | 正式 |
| 9 | `debug=0x14e` | 正式 |
| 10 | `boot-progress=1` | 正式 |
| 11 | `-no_slto_panic` | 正式 |
| 12 | `kextlog=0xfff` | 正式 |
| 13 | `native-ufs-root=1` | 正式 |
| 14 | `pmgr=2` | 正式 |
| 15 | `qcom-usb-debug=1` | 正式（组件） |
| 16 | `smp=1` | 正式 |
| 17 | `armcpu-spi-ipi=1` | 正式 |

## AMFI 补丁验证

| 步骤 | 结果 |
| --- | --- |
| 打补丁前 dry-run | `0x1adc914: 0x9400634b -> 0x17ffffd6 (b 0xfffffff00493586c)` |
| 打完再 dry-run | `already patched at 0x1adc914 (0x17ffffd6)` |
| 对应 VA | `0xFFFFFFF004935914`（文件偏移 `0x1adc914`） |

payload.json `kernel_sha256` = `f9d47ca2f7cc70a87d005bcd7eb0d5dc2c10607a48d0fe841b340e42efdd6fe1`
（打补丁后的内核）。

## 产物与 md5（2026-12-13）

| 产物 | 大小 | md5 |
| --- | --- | --- |
| `kernel/kernel.macho`（已打补丁） | 56,635,392 B | `6a887866a19f967f515925a764a3a721` |
| `payload/payload.img` | 134,217,728 B (128 MiB) | `c042e4a515ddaeb166ca3971c49907d6` |
| `/opt/in2020/boot/boot-ufs142.img` | 139,321,344 B | `b0f92157d38f05b1ad0849bce2d866a1` |
| UEFI FD（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` |

干净树证据：构建前 `git -C /opt/in2020/ufs52b-dev status --porcelain` 为空；
构建后仅有本轮新增的 `configs/ufs142-sec.toml` 与 `scripts/build-ufs142.sh`
（提交后为空）。`*.log` 已在 `.gitignore`。

## 上机判据（已通过）

1. panic=0，且 `AMFI: No PMGR?`（`@<fffffff0040619c4>:152`）不再出现。
2. boot task 出现并推进（`boottask` 非 0）。
3. 8 核：`kona cpu: cpus=8 avail=8 run=7`，`kona bootargs ... smp=1 armcpu-spi-ipi=1`。
4. 用户态正常：launchd/日志进入用户态阶段，无 rootauth/AMFI panic。
5. 若仍 panic：给出 panic 行（含地址与行号）与完整参数对比，不再盲目增加开关。

## 实机结果（ufs142，2026-12-13）

- 镜像：`/opt/in2020/boot/boot-ufs142.img`，md5 `b0f92157d38f05b1ad0849bce2d866a1`
  （与“产物与 md5”一致）。
- panic：**0**；ufs141 的 `"AMFI: No PMGR?"`（`@<fffffff0040619c4>:152`）未再出现。
- boot task：**44 个**，最后到 `launchd_cache_loader`。
- 8 核：`kona cpu: cpus=8 avail=8 run=7`。
- 用户态：backboardd（pid=55）在 t=120 仍存活（threads=3，`mach_msg` 等待）；
  SpringBoard 在 120 s 窗口内未退出。
- 结论：该一字补丁在实机成立，AMFI 的 PMGR 检查被**跳过**而非满足，因此 ufs142 仍只是
  bring-up 镜像；正式替代仍是官方 PMGR 集成，见 `docs/amfi-official-audit.md`。

## 风险与删除条件

- 该补丁让 AMFI ConfigurationSettings 初始化直接返回：AMFI 未初始化、安全策略被
  跳过，只用于 bring-up。`amfi_get_out_of_my_way=1`、`kona-skip-ignition=1` 与
  4 个安全开关同样不得进入正式集。
- 删除条件：官方 PMGR 路线落地（`CONFIG_XNU_SHENG_PMGR` + SM8250
  ShengPlatformPower provider + 可选 `early_security_init`/VerifiedRoot）后，
  删除构建期 `patch-amfi-skip-init.py` 调用、`amfi_get_out_of_my_way` 与
  `kona-skip-ignition`，见 `docs/amfi-official-audit.md`。
