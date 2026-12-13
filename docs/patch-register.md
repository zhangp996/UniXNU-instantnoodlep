# 设备补丁登记（item 18/E7）

本表由 `patches/xnu/series` 生成（2026-12-13），共 **60 条**：
2 条官方补丁的设备派生、2 条 QcomXnuUsbDebug 组件补丁、56 条自造/派生补丁。
`porting.toml` diagnostics 区的 `paths` 覆盖 `patches/xnu/**`，并以本文件作为证据。

## 退役/删除清单

| 补丁 | 结论 | 理由 |
| --- | --- | --- |
| `zzz-gopfb-console.patch` | **保留** | `zzz-video-console.patch` 的 hunk 仍删除 `bsd_init()` 里的 `gop_console_start()` 调用，并依赖本补丁引入的 `gop_console_*` 弱符号；直接删除会导致 video-console 补丁无法应用，需先 rebase video-console。当前由 `zzz-video-console` 拥有面板，gopfb-console 只作为切换前的设置半保留。 |
| `zzz-display52m/p` | 无悬空项 | series 与 `patches/xnu/` 均已无该文件/注释。 |
| `zzz-rootauth-bypass` / `zzz-map-track` | 保留（诊断门控） | 正式参数下不触发；删除条件见 porting.toml diagnostics。 |

## 全量登记

| # | 补丁 | 分类 | series 用途 |
| --- | --- | --- | --- |
| 1 | `native-smp-secondary.patch` | official (device-tuned) | Board patch paths, one per line in application order. SMP: eight CPU slots. native-smp-secondary raises the BCM2837 MAX_CPUS to 8 and widens the reset-vector MP |
| 2 | `zzz-boot-progress.patch` | official (device fork) | Minimal on-screen boot log + 1 Hz heartbeat, rebased to xnu-8796.121.2 (see docs/screen-log.md).  It must precede the USB console patches, which expect PE_kputc |
| 3 | `component:QcomXnuUsbDebug/patches/darwin22/0001-qcom-usb-debug-console.patch` | component patch | QcomXnuUsbDebug console tee and worker thread, selected from the component so the patches live once, with the module. They touch pe_kprintf/debug/printf/serial_ |
| 4 | `component:QcomXnuUsbDebug/patches/darwin22/0002-qcom-usb-debug-worker.patch` | component patch | - |
| 5 | `zzz-rootauth-bypass.patch` | self-made | Bring-up root authentication bypass: with no iBoot-signed root hash and no system-volume-auth-blob, FSIOC_KERNEL_ROOTAUTH cannot succeed. Only the diagnostic sw |
| 6 | `zzz-exec-diag.patch` | self-made | Temporary bring-up diagnostic for the init exec: prints the Mach-O header, the code-signing page size and the execve errno of every load_init_program candidate  |
| 7 | `zzz-mount-diag.patch` | self-made | 2026-12-10 boot-ufs10: report which filesystem became root (mockfs vs APFS) and panic after three failed mountroot attempts instead of looping silently. |
| 8 | `zzz-shared-region-diag.patch` | self-made | 2026-12-10 boot-ufs11: name the empty shared region, probe the dyld shared cache paths, and log every shared_region_map_and_slide_2_np request/result. |
| 9 | `zzz-cryptex-probe.patch` | self-made | 2026-12-10 boot-ufs12: name the SystemOS APFS block device, read its NXSB, and (kona-cryptex-mount=1) attempt an APFS union mount on / before launchd. |
| 10 | `zzz-systemos-mount.patch` | self-made | 2026-12-10 boot-ufs13: mount the SystemOS APFS cryptex from launchd scratch under the explicit kona-allow-unverified=1 switch and probe the dyld cache at the cr |
| 11 | `zzz-owner-bringup-stubs.patch` | self-made | 2026-12-10 boot-ufs15: bring-up definitions of the verified-block owner APIs so the documented owner SystemOS-union mount links and runs unverified under kona-a |
| 12 | `zzz-dyld-stderr.patch` | self-made | 2026-12-10 boot-ufs22: count every shared-region syscall number from pid 1 and copy pid 1 write/writev output into the kernel log (dyld explains its abort). |
| 13 | `zzz-gopfb-console.patch` | self-made | GopFramebuffer GOP console: boot_progress hands the panel to osfmk/kern/gop_console.c at bsd_init (kprintf/stage/heartbeat/panic forward there).  Display-only;  |
| 14 | `zzz-dyld-file-probe.patch` | self-made | boot-ufs26: read /usr/lib/dyld at the pid1 spin offsets (0x11990, 0x7f2c) during bsd_init, after the cryptex probe, and print the hex + va_size. |
| 15 | `zzz-pid1-stack.patch` | self-made | boot-ufs27: record the pid1 copyinmap errnos and read the user stack at SP so the caller of the spinning stub is visible in the log. |
| 16 | `zzz-region-vnode.patch` | self-made | boot-ufs28: print the vm_object/pager details and the vnode path of the pid1 region so the owning file (launchd vs dyld) is named. |
| 17 | `zzz-video-console.patch` | self-made | boot-ufs30: the official XNU video console (osfmk/console/video_console.c) owns the panel: initialize_screen() maps boot_args->Video and vc_* draws the text.  T |
| 18 | `zzz-mtrap-exit.patch` | self-made | boot-ufs30 (mtrap diag): print the negative-trap return value for pid1, the mach_trap_table[10]/[26]/[28] mapping, the _kernelrpc_mach_vm_allocate_trap argument |
| 19 | `zzz-cs-alive.patch` | self-made | boot-ufs32: 1 Hz `kona alive:` heartbeat and the 5 s watchdog on the video console (kprintf, one tee), CS hash cache progress (kona cs: prepare ... with name/by |
| 20 | `zzz-cs-prepare.patch` | self-made | boot-ufs34: after the SystemOS mount and before launchd is exec'd, read the dyld shared cache code signature blob from each dyld_shared_cache_arm64[.01-.03] and |
| 21 | `zzz-map-track.patch` | self-made | boot-ufs35: force kprintf on (the DEVELOPMENT default disables it, which hid every kprintf line), dual-print the trap/sampler/heartbeat trace, trace the shared- |
| 22 | `zzz-kprintf-scope.patch` | self-made | boot-ufs36: restore the upstream kprintf default (off in DEVELOPMENT) so the SystemOS mount never drives the Qcom USB tee, then enable kprintf from load_init_pr |
| 23 | `zzz-alloc-trace.patch` | self-made | boot-ufs37: trace the -10 trap inside the allocator (kprintf-only points, a 5 s watchdog and alloc_point= in the 1 Hz heartbeat) to find where pid1 blocks after |
| 24 | `zzz-call-trace.patch` | self-made | boot-ufs38: trace every pid1 BSD syscall and negative mach trap (enter/exit, first 300), the mach_msg arguments, and a 5 s watchdog that names the last call wit |
| 25 | `zzz-plookup-trace.patch` | self-made | boot-ufs39: split the -10 port lookup into sub-points (ipc_port_translate_send / kobject conversion), mark copyin enter/return, and print the pid1 thread state/ |
| 26 | `zzz-fault-trace.patch` | self-made | boot-ufs40: trace the pid1 copyin fault inside vm_fault (entry, map lock, object/entry/resident, vm_fault_page, page grab, compressor, pager, vm_fault_enter) an |
| 27 | `zzz-copyio-trace.patch` | self-made | boot-ufs41: trace copyin (80..84) and the kernel data-abort/vm_fault hand-off (90..92) for pid1, and paint PANIC: <message> on the GOP console. |
| 28 | `zzz-native-pan.patch` | self-made | boot-ufs42: enable native ARMv8.1 PAN for BCM2837 (PAN was compiled out, so copyin's user_access_enable/disable were no-ops and copyin retried forever). |
| 29 | `zzz-abort-cap.patch` | self-made | boot-ufs42: cap the repeated pid1 copyin-abort prints at 32 so a PAN fault retry loop cannot flood the serial log. |
| 30 | `zzz-sysctl-trace.patch` | self-made | boot-ufs43: trace pid1 sysctl(202) end to end: the 6-word MIB and namelen (point 100), sysctl_root entry and geometry lock (101/102), the matched OID path such  |
| 31 | `zzz-ufs44-sysctl-path.patch` | self-made | boot-ufs44: after the flashed ufs43 produced no `kona sysctl:` line at all, name the dispatcher target right before sy_call (is_sysctl against the real `sysctl` |
| 32 | `zzz-ufs44-diag-safe.patch` | self-made | boot-ufs44 (safety): the ufs43 watchdog dump was one printf() whose os_log command exceeded OS_LOG_BUFFER_MAX_SIZE (256 B for KERNEL), so os_log asserted in lib |
| 33 | `zzz-ufs45-syscall-stages.patch` | self-made | boot-ufs45: ufs44 still never reached the pre-sy_call dispatch print, so the stall is between unix_syscall entry and the call.  Staged probes for pid1 + code 20 |
| 34 | `zzz-identity-owner-ufs46.patch` | self-made | boot-ufs46: print the /chosen identity the AMFI policy reads, and make the owner volume lookup wait for the APFS volume slice (like the diagnostic SystemOS moun |
| 35 | `zzz-ufs47-amfi-owner.patch` | self-made | boot-ufs47: move the cs blob policy parse before ubc_cs_blob_add (the ufs46 post-error parse was a use-after-free and aborted at kona_cs_prepare_one+0x37c), pri |
| 36 | `zzz-ufs48-ignition-owner.patch` | self-made | boot-ufs48: development policy - dyld skips libignition - so the Image4/AMFI security.mac.img4.ignition_blob sysctl returns ENOENT for pid1 before the prelinked |
| 37 | `zzz-ufs49-carrier-union.patch` | self-made | boot-ufs49: enable/instrument the owner dyld-cache carrier for the union SystemOS mount (SystemOS UUID + /System/Library/Caches/com.apple.dyld), run the carrier |
| 38 | `zzz-ufs50-cryptex-open.patch` | self-made | boot-ufs50 route A: mount the SystemOS volume at /System/Cryptexes/OS too (iOS 16 dyld's default shared-cache path), print kona cryptex mount + a boot-time carr |
| 39 | `zzz-ufs51-data-mount.patch` | self-made | boot-ufs51: mount the packed Data seed read-write at /private/var, print the seed/mount/write-test result, keep a failed Data mount or boot-manifest publish fro |
| 40 | `zzz-display52.patch` | self-made | boot-ufs52: GOP test pattern + display probe (framebuffer geometry, provider metaclass lookup, backlight state).  Display-only; the provider itself needs the 87 |
| 41 | `zzz-display-audit.patch` | self-made | boot-ufs52c: 8796 legacy display ABI audit probe (C++ IOKit metaclass/vtable dump; evidence only, no provider publish). |
| 42 | `zzz-display-geometry.patch` | self-made | boot-ufs52g: share the color-bar geometry reader with the NativeLegacyDisplay provider (PE_current_console() returns 0 on success, so the old test could never p |
| 43 | `zzz-exit-diag.patch` | self-made | boot-ufs52i: per-process exit diagnostics (status/xsig/xcode/last_syscall/lastpc) for SpringBoard/backboardd/contextstored/donotdisturbd/biomed, crash-line sysc |
| 44 | `zzz-exc-diag.patch` | self-made | boot-ufs52j: EXC_BREAKPOINT scene diagnostics (pc/lr bytes, shared-cache map, cache-file bytes, fp chain, dyld image path) for SpringBoard/backboardd. |
| 45 | `zzz-display-identity.patch` | self-made | boot-ufs52k: publish the genuine IOMobileFramebufferLegacy class after the audit starts IOMobileGraphicsFamily, so class-name matching finds it. |
| 46 | `zzz-exc-symbols.patch` | self-made | boot-ufs52m: skip loading IOMobileGraphicsFamily (kernel-owned class-name chain) so the names stay free and no duplicate OSMetaClass registration can panic. boo |
| 47 | `zzz-bbtrace.patch` | self-made | boot-ufs52p: mine backboardd/FrontBoard ASCII strings from the dyld cache and on-disk backboardd to learn the IOKit names/properties they expect. boot-ufs52q: t |
| 48 | `zzz-display-defer.patch` | self-made | boot-ufs53k: run the display/legacy probe only after SystemOS + Data mounts; the early bsd_autoconf path no longer loads the family before mounts. |
| 49 | `zzz-ufs54i-backtrace.patch` | self-made | boot-ufs54i: backtrace.c arm64 sign-extension assert -> x86_64 sentinel fallback; a PACized/bad unwind frame must not turn the panic report into a second panic. |
| 50 | `zzz-smp-diag.patch` | self-made | boot-ufs55: merge the 8-core SMP work into the display mainline.  Read-only: the 1 Hz `kona alive:` line gains cpus=<ml_get_cpu_count()> boot=<cpu_number()>, an |
| 51 | `zzz-in2020-input-diag.patch` | self-made | IN2020 S6SY791 input diagnostic (stage 1/2). |
| 52 | `zzz-kona-diag-recover.patch` | self-made | boot-ufs128: read-only candidate-path probe for IOGraphicsFamily in the delayed kona bbdump thread (kona-kextfind=1); prints rv/size per path and the first 4 Ki |
| 53 | `zzz-kext-find.patch` | self-made | boot-ufs128: read-only candidate-path probe for IOGraphicsFamily in the delayed kona bbdump thread (kona-kextfind=1); prints rv/size per path and the first 4 Ki |
| 54 | `zzz-uitrace.patch` | self-made | boot-ufs131: serial-first port of the official UniXNU UI stack trace (radix-64 PC/LR/FP rows decodable by scripts/decode-boot-ui-trace.py) and the uncaught-exce |
| 55 | `zzz-sheng-platform-power.patch` | self-made | boot-ufs143: call sheng_pmgr_run() after bsd_bufferinit() so the ApplePMGRNub exists for AMFI; CONFIG_XNU_SHENG_PMGR=1 links build/sheng-platform-power/libShengPlatformPower.a. Renamed from sheng-platform-power.patch into the zzz tail per the official late-patch (zzw/zzy/zzz) ordering; still position 55 between the old zzz diagnostics and the ufs14x additions. |
| 56 | `zzz-ufs145-owner-auth.patch` | self-made | boot-ufs145: root/cache authorization uses native_ufs_device_authorized (media UUID + signed policy) instead of the kona-allow-unverified bring-up bypass. |
| 57 | `zzz-ufs145-boot-manifest.patch` | self-made | boot-ufs145: publish the boot manifest with this board's root UUID and the authenticated policy envelope hash instead of the sheng UUID and the return-0 stub. |
| 58 | `zzz-ufs145-dyld-log.patch` | self-made | boot-ufs145: print the dyld flags value so bit 3 (no ignition) is directly observable on the serial console. |
| 59 | `zzz-ufs146-media-inventory.patch` | self-made | boot-ufs146: dump every IOMedia identity and prepared UFS window policy before the owner cache mount (SystemOS diagnosis). |
| 60 | `zzz-ufs147-owner-debug-gate.patch` | self-made | boot-ufs147: gate the owner dyld-flags and media-inventory prints behind kona-owner-debug=1 (default off; the formal set never passes it). |
