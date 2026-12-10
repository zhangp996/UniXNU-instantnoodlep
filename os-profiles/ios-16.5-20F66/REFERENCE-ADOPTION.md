# 参考镜像前段采纳记录（2026-12-10，第 2 版）

完整技术记录（参考 FV 39 个 FFS、参考 MemoryMapLib 46 条的源码/二进制对照、
DarwinBoot 重建测量）在核心仓
`UniXNU/profiles/os/ios-16.5-20F66/REFERENCE-ADOPTION.md`。

字节一致结论：参考 DarwinBoot 的对应源码提交未找到（公开 `3c75734`/`8544957`
重建 20,992 B，10-27 sheng 源码 20,480 B，参考 PE 22,016 B，差值为
RootPolicies 侧车死代码）；行为已按参考对齐（4 GiB 窗口 / 46 条内存表 /
占位符），不为字节一致回退 loader app。

## 采纳

- **参考 MemoryMapLib 源码整文件采用**：
  `UniXNU-instantnoodlep-10-27/uefi/Platforms/OnePlus/instantnoodlepPkg/
  Library/MemoryMapLib/MemoryMapLib.c`（46 条 = 33 DDR + 13 MMIO）。关键：
  `DXE Heap` 0x9E800000..0x9F000000（8 MiB，`Conv/WRITE_BACK`，必须可执行）、
  `Free High` 0xA0000000+256 MiB、`RAM Bank 2` 0xC0000000+3 GiB、
  `RAM Bank 3` 0x180000000+4 GiB（4 GiB 连续窗口），MMIO 含 GIC/UFS/GCC/
  QUPV3/GPU SMMU/PMIC ARB。
- **DarwinBoot 采用 10-27 sheng 源码**：
  `UniXNU-instantnoodlep-10-27/uefi/patches/unixnu/DarwinBootPkg/Driver/
  DarwinBoot.c`，core 仓 vendored 普通文件（提交 `c794b7d`，无 gitlink）。重建 PE 20,480 B
  （.text 0x34D0/13,824，.data 0x1070/4,608）；参考 PE 22,016 B（.text
  0x3A08/15,360，.data 0x1084/4,608），差 1,536 B text + 0x14 data 正是参考
  PE 里的 RootPolicies/VROOTB01/com.apple.kernel 侧车代码，10-27 源码还没有；
  两边 ADT 都没启用 RootPolicies，所以对本次启动是死代码。旧 boot-audit 的
  40,960 B PE 是当前 upstream HEAD（window-auto/excluded/loader-inputs/
  outside/DT 扫描），不是本地诊断补丁。
- **窗口**：`[payload.adt] owned_memory_size = "0x100000000"`（4 GiB）。
- **删除的自加区域**：`Kernel`、第二份 `DXE Heap`、`MPSS EFS`、`TZApps
  Reserved`、`PIL Reserved`、`Sched Heap`、`FV Region`、`ABOOT FV`、
  `SEC Heap`、`MMU PageTables`、`Log Buffer`、`Info Blk`、`DBI Dump`，以及旧表
  的 IMEM/CRYPTO/AOSS/TLMM/APSS_HM 等设备窗口（参考表没有，参考镜像同板启动）。
- **trust cache**：payload 侧把 IMG4 里的 Apple v2 66,240 B 包成 fileset
  66,248 B，sha256 `96f873df1f5b6b39dbc15d23f8ac04585f7c8c7fce687e80c0ff458951737edb`。

## 保留

- 身份 `iPhone10,3` / `D22`（不照搬参考 iPad7,1/J120）。
- RAMDisk 是 dense（`packed_data_ramdisk=false`），ADT 槽位用 `RAMDisk`；
  DarwinBoot 同时认 `RAMDisk`/`PackedRAMDisk`，语义等价。
- 不写 `GpuAddon` 占位符（无 addon 文件；照抄会被 DarwinBoot 拒绝）。
- 参考的 39 个驱动全在；本机另有 16 个（USB/AdvancedLog/RamManager/ACPI/
  BDS-UI/开机图）。

## 产物

- `/opt/in2020/boot/boot-refpre.img`：139,321,344 B，
  md5 `30132e08fd7c86acda085eebebe23af1`，
  sha256 `c5196a75a71ac87a50c41d5f4c6ea8c76ec1d98b8edf0b4d54beaf01578f08e8`。
- FD：4,194,304 B，sha256 `b5ed8475c4d324e13a8a805d8725285a61eb54c57be567cf8c4f1c081b2c7b4b`；
  内层 FV 2,756,616 B / 55 FFS；DarwinBoot PE 20,480 B /
  `d41e71adda1a045808525f8f57b2b6435fa6e840cafcca1c2da17fc6364ca9c2`。
- boot.json：`ramdisk_address 0x2400000`、`dtb_address 0x1f00000`、
  `size_mib 128`、`header_version 2`、`shim_bytes 112`、`reproducible=true`。

## 实机结果与 boot-refpre3（2026-12-10）

- v2（md5 30132e08）上机：4 GiB 窗口在 RAM Bank 3 分配成功（window=4294967296），
  失败在 ramdisk——packed seed 被当 dense，按逻辑 8 GiB 展开，Used 8.66 GB >
  4 GiB，报 EFI_BAD_BUFFER_SIZE。
- 修复：`packed_data_ramdisk=true`，ADT 写 PackedRAMDisk，DarwinBoot 用
  UniXNUReadFile 的文件大小 1,032,320 B；payload.py 增加 packed seed 断言。
- `/opt/in2020/boot/boot-refpre3.img`：139,321,344 B，
  md5 `e9cca43018897cc5d22082040150252a`，
  sha256 `1e3e13d3a9c82f9960df7c79d0d2c7e503e64df90dc2ae595a87e675c03c02c0`。

## boot-refpre4（2026-12-10，入口探针）

- boot-refpre3 实机已过绿色交接条（EXIT BootServices 后 900E），说明 4 GiB 窗口/
  PackedRAMDisk/fileset trustcache/ADT 全部通过，崩溃在内核入口阶段。
- boot-refpre4 装 stage 1 蓝条 + stage 2 品红条 + stage 3 MMU 后 6 秒复位
  （`panic_screen=false`：panic 探针 0xA1F 与 stage 3 的 0x9D0 padding 冲突）。
- `/opt/in2020/boot/boot-refpre4.img`：139,321,344 B，
  md5 `e840eefcf9ca38485d72f7554487f05a`，
  sha256 `7c63628fd26f7d13c554698fb2562c79442a51bb4a8bf7b47f370e925e95247c`。

## boot-refpre5（2026-12-10，panic 屏幕）

- boot-refpre4 实证 MMU 已打开（绿→蓝→品红→6 秒自动复位），崩溃点移到 MMU
  打开后的早期内核路径。
- boot-refpre5 只装 panic 屏幕（`panic_screen=true`、`--no-reset`，无 stage 3），
  参数加 build-tag=refpre5 / kextlog=0xfff / cs_debug=0x40。
- `/opt/in2020/boot/boot-refpre5.img`：139,321,344 B，
  md5 `1699753fb1fbc2e3ec526f09abd8b645`，
  sha256 `767ddf6e0856f3546da8685a191ad121365f4fa8b01c5fe7a67ad91d47f602c9`。

## boot-refpre6（2026-12-10，reset-after _arm_vm_init）

- refpre5 无 panic 文本：内核无 CONFIG_XNU_DT_PANIC_REGION、ADT 无
  pram/embedded-panic-log-size，且 panic 屏幕需要 vinfo/console，当前停点早于
  PE_create_console；另因 MACHINE_CONFIGS=BCM2837，PE_create_console 会映射
  BCM2837 的 0x3C0FC000（首要嫌疑）。
- refpre6 用 stage 4：`_arm_vm_init` 返回后等 6 秒复位（一次回答一个问题）。
- `/opt/in2020/boot/boot-refpre6.img`：139,321,344 B，
  md5 `570fc9085ff273435217041fc5be44e2`，
  sha256 `b9fdecb967b485e9978452cb929de7c80d3ee1f427ce3961f0ad9e638436f7be`。

## boot-refpre7（2026-12-10，reset-after _PE_create_console）

- refpre6（md5 570fc908）6 秒后复位 = 已过 `_arm_vm_init`。
- refpre7 打 `_PE_create_console`（_arm_init 第 45 个调用），验证 BCM2837
  0x3C0FC000 嫌疑：6 秒复位 = console 创建返回；立即 900E = 死在之前/之中。
- `/opt/in2020/boot/boot-refpre7.img`：139,321,344 B，
  md5 `0253c8adc4b893ead380a65eb483b0e4`，
  sha256 `4cce8aba977cdd7ac97309e1d86c00b4d6d91815d37161e46cfcc1ae977e44fa`。

## boot-refpre8（最终版，2026-12-10：panic screen + DT_PANIC_REGION 内核）

- 新内核 md5 9979c698 / sha256 2630bd6b，CONFIG_XNU_DT_PANIC_REGION=y；
  ADT 加 pram reg=0x9F400000/0x800000，embedded-panic-log-size=0x800（各 1 份）。
- 本版不装 stage-4，只装 panic 屏幕（--no-reset），args 加
  build-tag=refpre8 kextlog=0xfff（去掉 cs_debug）。
- `/opt/in2020/boot/boot-refpre8.img`：139,321,344 B，
  md5 `8975bb05d7bba49f34935aec8cc079ac`，
  sha256 `d69fb095b8c6be9a307a868fa355f4dbf48c713e8ddec30b1c1c01f7aaac0e43`。
- 上一版 15 秒 stage-4 的 refpre8（md5 faf6f600）已被本版取代。

## boot-refpre9（2026-12-10，reset-after _PE_init_printf，15 秒）

- 实机 refpre8（15 秒 stage-4，md5 faf6f600）品红后约 15 秒复位 =
  `_PE_create_console` 已返回，BCM2837 排除，停机在其后。
- refpre9 打 `_PE_init_printf`（#46），15 秒；其余同 refpre8。
- `/opt/in2020/boot/boot-refpre9.img`：139,321,344 B，
  md5 `0cd892318d30172e89d934fd17da5060`，
  sha256 `4e1a656cfcf14bf9a842b65429354e04422afe8a1f093b4ef245f1c0da257ec0`。

## boot-refpre9（policy 版，2026-12-10）

- panic 帧符号化：AppleImage4（0x49xxxxx 三帧）→ OSKext::start/load →
  KLDBootstrap::loadSecurityExtensions → mac_policy_initmach →
  kernel_bootstrap_thread；0x73FC4A0 是 Call_continuation，不是 panic 代码。
- `2` = ENOENT：AppleImage4 的 mac_policy_initmach 要 iBoot 的 /chosen policy。
- 本版只补 policy（mix-n-match-prevention-status=0、相关 u32、
  boot-manifest-hash 48B、manifest-properties/BNCH 32B），保留 panic 屏幕。
- `/opt/in2020/boot/boot-refpre9.img`：139,321,344 B，
  md5 `72ff73a0c4b0892314b8cb33fe9cb212`，
  sha256 `34a0ab127fab2d2dbd260e10a99f2f907a3273fec5ca043d8d6618747052bd21`。

## boot-refpre10（参考策略版，2026-12-10）

- 从参考 ADT 读出并照原值发布五个 /chosen u32：amfi-only-platform-code=0、
  certificate-production-status=0、effective-production-status-ap=0、
  certificate-security-mode=1、effective-security-mode-sep=1；参考没有
  mix-n-match-prevention-status/boot-manifest-hash/BNCH，本版先不造；
  text-fixups 是参考 IPSW 的 dyld cache 修复条目，不复制。
- 保留 panic 屏幕；`/opt/in2020/boot/boot-refpre10.img` 139,321,344 B、
  md5 `bc51de7eb7a2bcf66ba090e9422933ed`、
  sha256 `a679a01a9ca522b26644df4d436b60fba7c5a7dce6fc4fbf2f12d635b662484d`。
- 备选：refpre9（md5 72ff73a0）是带试探性 mix-n-match/BNCH 的超集。

## boot-refpre10（CPU 修复版，2026-12-10）

- panic 前进到 AppleARMCPU：AppleARMPlatform/IOService::startCandidate 链上，
  `/cpus` 校验失败；参考 ADT 用 `arm,cortex-a55`/`arm,cortex-a77`，我们是
  `qcom,kryo`。
- 修复： DTS 里 &cpu0-3 标 `unixnu,adt-compatible="arm,cortex-a55"`、&cpu4-7 标
  `arm,cortex-a77`，生成器优先采用；GIC 以 `unixnu,adt-name="intc"` 导出到
  `/arm-io`；保留实机通过的 Image4 policy 与 panic 屏幕。
- `/opt/in2020/boot/boot-refpre10.img` 139,321,344 B、
  md5 `13a8f737125131b332d9694627c5a7c2`、
  sha256 `e8bf500d542f104b3bcdfed489af130893fe2f643c95f94298b34afa70a7af3f`。

## boot-refpre11（CPU 修复，基线 refpre9 72ff73a0，2026-12-10）

- 基线用 refpre9（72ff73a0）的 ADT：五个 u32 + mix-n-match-prevention-status +
  boot-manifest-hash + BNCH + pram + embedded-panic-log-size；其上只加
  /cpus（cpu0-3 a55、cpu4-7 a77）与 /arm-io/intc；panic 屏幕保留。
- refpre10（bc51de7e）已作废，不作为基线。
- `/opt/in2020/boot/boot-refpre11.img` 139,321,344 B、
  md5 `bf0e5398f12aa3ab4e46f3765ee6d539`、
  sha256 `5247a99ccfaa52c595cb4824808a83a816b575e9db027f6bbbde2998ba7e5355`。

## boot-refpre11（intc 对齐，2026-12-10）

- pc 0x78BADEC = IODTGetICellCounts+0x2c，lr = IODTMapInterruptsSharing+0x290；
  x0=NULL 空指针读（far=0）。根因：intc 有 interrupts + 自引用 interrupt-parent，
  但 IOKit 只给 `#interrupt-cells` + `AAPL,phandle` 的节点登记 phandle，
  FindPHandle 返回 NULL。
- 修复：intc 对齐参考——#interrupt-cells=4、redistributor-stride=0x20000、
  删除 interrupts/interrupt-parent。其余（Image4 policy、CPU compatible、
  panic 屏幕）不动。
- `/opt/in2020/boot/boot-refpre11.img` 139,321,344 B、
  md5 `b25845c8326f19356e084e39224da2b4`、
  sha256 `e5579de4eb8040c4e8094f036ad31f625e9ff83d6acea394e05be450fd67c6c1`。

## boot-refpre12（intc 参考形状，2026-12-10）

- pc 0x78BADEC 在内核 __TEXT_EXEC（文件偏移 0x8B6DEC），是
  IODTGetICellCounts+0x2c，不是 AppleARMPlatform；lr 0x78B910C 是
  IODTMapInterruptsSharing+0x290。调用点 0x78B90AC 在节点有
  interrupt-controller、无 interrupt-parent 时把 x26 置 0，0x78B9104 把
  x0=x26 传给 IODTGetICellCounts，后者 `ldr x8,[x0]` 空指针读。
- 旧 intc 带 interrupts + 自引用 interrupt-parent + 普通 phandle；
  IOKit 的 AddPHandle 只登记 AAPL,phandle，FindPHandle 解析不到。
- 修复：intc 与参考一致（#interrupt-cells=4、redistributor-stride=0x20000、
  删 interrupts/interrupt-parent）。
- `/opt/in2020/boot/boot-refpre12.img` 139,321,344 B、
  md5 `0ec04d6bf99319c5010be8b8ce9345a9`、
  sha256 `7c902ab36b44a3c7f764cd5d59df6d17622bf830559c6ebd54be95646e0610be`。

## boot-refpre13（NativeAES 关闭，2026-12-10）

- 0x4A80038 是零页，符号 IOAESAccelerator 构造；SoftwareAES NativeAES 构造里的
  `bl 0x4A80038` 是 prelink 未重定位的 kernel→component 分支
  （instruction_relocation_complete=false，bindings 无该 site）。
- 修复：defconfig 关闭 CONFIG_XNU_NATIVE_AES，重构内核；
  NativeAES 符号/个性/bl 引用均为 0。
- 新内核 sha256 c224d03c…；`/opt/in2020/boot/boot-refpre13.img` 139,321,344 B、
  md5 `221d76aa980ba9a19c43ad6dc33a7d27`、
  sha256 `4f2fcf60d362cd2d97c486589f6b9ee8ed7a1740c57bcd31798dd90e41556f00`。

## AMFI 排除尝试（2026-12-10，未出镜像）

- XnuPrelink 已支持 `[kernel.prelink] exclude`（native_prelink/emit_prelink/
  wrapper/kernel.py 全链路），空列表时输出不变。
- 排除 AMFI 在 prelink 层被拒：`Undeclared pointer dependency
  com.apple.driver.AppleMobileFileIntegrity from com.apple.security.sandbox`；
  指向 AMFI 的指针 sandbox 11、IOMobileGraphics 2、IOGPU 2（另 650 条在 AMFI
  内部），闭包只少 AMFI 一个。
- 替代是 PMGR nub（fuxi 的 SHENG_PMGR 路线，本树无该 archive，需要为 SM8250
  实现/移植）或 AMFI stub；见核心 REFERENCE-ADOPTION.md 附录 Q。
- 最新镜像仍是 boot-refpre13（md5 221d76aa…）。

## boot-refpre14（AMFI init stub，2026-12-10）

- 10-27 参考用的是 `scripts/patch-amfi-nopmgr.py` 二进制补丁，不是真 PMGR；
  其地址不可移植。我们找到本内核 AMFI 的 No PMGR panic 调用
  0xFFFFFFF00494E678（ConfigurationSettings.cpp:152），冷块无 epilogue，
  改为 stub kmod start 的 trampoline：0x4942784 `br x2` -> `b +4`
  （`mov w0,#0; ret`）。
- 脚本 `scripts/patch-amfi-skip-init.py`；内核 md5 1b3037af…、sha256
  e5f2c253…；镜像 `/opt/in2020/boot/boot-refpre14.img` 139,321,344 B、
  md5 `20133780e84d9eb2c2b72bd5a9e8501f`、
  sha256 `b10f5d7e9c83ebe8b978c8945c2bd45b83ca0b2abe64d7e3b80dc8cc137a1e4c`。

## boot-refpre15（AMFI ConfigurationSettings 分支补丁，2026-12-10）

- refpre14 的 0x4942784 补丁在镜像里但不在执行路径；真实分支是
  0x4935914 `bl 0x494E640`（ConfigurationSettings.cpp:152 的 fatal helper）。
- 补丁：0x4935914 `0x9400634B` -> `0x17FFFFD6`（b 0x493586C 同函数 epilogue），
  脚本 scripts/patch-amfi-skip-init.py，已通过 [kernel.prelink] patches 接进
  kernel.py 的 prelink 步骤（该集成路径本轮出现复用旧输出的问题，镜像的这次
  改动是对最终 kernel.macho 直接应用同一脚本后构建并核对）。
- 内核 md5 2e0d83c4… / sha256 c19c5520…；镜像
  `/opt/in2020/boot/boot-refpre15.img` md5 `c0a6fe0399c9f34a0cecd110c77b1d93`、
  sha256 `717657737715e6340285bb08c813bc892fa07fb01b845efbcae367238a4e774b`。

## refpre15 的 `ret` 方案验证（2026-12-10）

- coordinator 提议 0x4935914 改 `ret`；验证不成立：0x493590C 是函数 0x4935730
  （由 0x49356F8 `bl` 进入）的冷尾块，帧在（SP-0x50），x30 不是调用者的
  0x49356FC，`ret` 会栈破坏；调用者也不使用该函数的 w0。
- 原字是 0x9400634B（不是 0x9400034B）；保留 `b 0x493586C` epilogue，
  refpre15 不变：md5 c0a6fe03…。

## boot-refpre16（纯 pipeline，2026-12-10）

- prelink 复用真因：`[kernel.prelink] patches` 的脚本此前从 ctx.tree 快照解析，
  tree 里的副本是旧 kmod-start 版本；现改为优先 device 仓，并把 native/
  kernelcache/tool/patch 脚本 sha256 等纳入 `prelink_key` 写进 kernel.json。
- 验证：第二次 build prelink 命中 `prelink up to date`；改脚本 sha 会强制重跑并
  产出不同 md5；删除输出后纯 pipeline 自动得到 branch 0x17FFFFD6 的 kernel。
- 镜像 `/opt/in2020/boot/boot-refpre16.img` 139,321,344 B、
  md5 `0da125654ce9614fbada06e88177b06b`、
  sha256 `e9f78c45547c7b4ca74161881815a472b71f7ed849fe629b8dc3b82bc346f4b8`；
  payload kernel 偏移 0x19DA914 = 0x17FFFFD6。
