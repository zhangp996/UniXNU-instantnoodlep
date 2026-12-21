# xnu-8796 / iOS 16.5 prelink record

Every input below was read from the pinned restore image; no value is a placeholder.
The kernel it prelinks is the source-built native kernel from `PATCH-TRIAGE.md`.

> **Earlier snapshot.** This file records the prelink against the reference
> iPadOS 17.7.11 root set (31 ids) and its `55,611,392` byte output. The
> authoritative `profiles/os/ios-16.5-20F66` record uses the iOS 16.5 list
> instead — 29 explicit roots, 30 components, `55,603,200` bytes — so the root
> count and the artifact hash below no longer describe the delivered profile:
> 「待核对」. See `README.md` in this directory.

## Inputs and sources

| Input | Value | Source |
| --- | --- | --- |
| Native kernel | `build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped` | `./unixnu build kernel` on xnu-8796.121.2 |
| Kernelcache | `/opt/UniXNU/out/ipsw/20F66/kernelcache.decompressed` | IPSW `KernelCache` IM4P, LZFSE, arm64 slice; sha256 `e6fa75598f47b5a9460a60913e2ac8e4cd6cd60eb475bb31da65b68ffbcfdad5` (matches the profile pin) |
| `__PRELINK_INFO.__info` | va `0xfffffff007bb8000`, file offset `0x2d60000`, size `0x328000` | kernelcache segment table |
| Slide | `-0xdcc000` | native `__PRELINK_TEXT` va `0xfffffff004004000` (`ARM64_PLKSEG_ADDR`) minus original `__PRELINK_TEXT` va `0xfffffff004dd0000` |
| Roots | 31 reference boot-critical bundle ids, all present | reference iPadOS 17.7.11 profile set, verified against this kernelcache's `_PrelinkInfoDictionary` |
| Early security initializer | unset (see below) | contract in `kits/XnuPrelink/patches/xnu-10063.141.1-security-init.patch` |
| Prelink patches | `xnu-10063.141.1-security-init.patch`, `xnu-10063.141.1-sparse-index.patch` | `kits/XnuPrelink/patches/`; both apply unchanged to xnu-8796 and are now in the 8796 series |

The `slide` is not copied from the iPadOS profile. That profile's `-0x1000000` moves the
coalesced range somewhere the native kernel did not reserve; the emitter rewrites the
coalesced segment VAs to `original + slide`, so the value is measured from the two images.

## Roots selection

The reference boot-critical set is the semantic starting point. The prelink planner is the
ABI audit: `plan()` reads `_PrelinkInfoDictionary`, follows each root's `OSBundleLibraries`
closure, treats `OSKernelResource` entries (the `com.apple.kpi.*` records) as kernel
interfaces, rejects an undeclared pointer dependency, and rejects a missing root. On this
kernelcache that closure validates as:

- 30 executable components,
- 7 kernel interfaces (`com.apple.kpi.{bsd,dsep,iokit,libkern,mach,private,unsupported}`),
- 65,319 pointer bindings, 235,530 PC-relative encodings preserved,
- 0 missing roots out of the 31 the reference profile pins.

The resulting list is in `[kernel.prelink] roots`. A codeless root is accepted by the
planner only when it carries IOKit personalities and no executable fields.

## Early security initializer (unset, by contract)

`OSKext::start` calls the address only when the selected security extension carries a
`_NativePrelinkEarlySecurityInit` OSNumber, `AppleSecurityExtension = true`, and the result
of `value + vm_kernel_slide` is 4-aligned inside a read-execute, non-writable segment of
that module. `com.apple.driver.AppleMobileFileIntegrity` is the reference choice; its
`__TEXT_EXEC` is `0xfffffff0056fe000..0xfffffff00571b764` in this kernelcache.

Two facts stop a sourced value here:

- the kext's symbol table is empty (0 symbols), so there is no name to look up, and
- the kext's `kmod_info_p.start` (`0xfffffff00570e774`) has type
  `kern_return_t (*)(kmod_info *, void *)`, while the hook calls `void (*)(void)`.

Identifying the `void(void)` pre-lockdown initializer is a reversing task on a stripped
kext. Until it is measured the profile leaves `early_security_init` unset; the emitter
skips the path and `OSKext` still starts AMFI through its ordinary start routine. This is a
recorded missing input, not an invented address.

## Libm coefficient tables

`com.apple.kec.Libm` keeps float/double coefficient tables in `__TEXT_EXEC` between function
epilogues. The instruction inventory decodes those words as code and rejected the first
PC-relative word that leaves the component extents (`0xfffffff005b8e1cc`). The emitter's
known-inline-data table does not match this A11 table, so `scripts/emit-prelink-8796.py`
derives each offending range from the pinned kernelcache: it takes the nearest `ret
(0xd65f03c0)` before the encoding as the start and the next `stp x29,x30,[sp,#-N]!
(0xa9807bfd | imm7)` prologue as the end, then adds the exact content (16-byte prefix,
byte count, SHA-256) to the emitter's known inline data and retries.

For this kernelcache the derived range is `0xfffffff005b8e054..0xfffffff005b8e520` (1228
bytes) after `ret` at `0xfffffff005b8e050` and before `stp` at `0xfffffff005b8e520`. The
report lists 10 known inline-data ranges in total; the wrapper refuses to continue if an
encoding is not inside a derived ret/prologue range.

## Command and output

```sh
./unixnu build prelink
```

- Output: `out/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho`
- 55,611,392 bytes, Mach-O 64-bit arm64 `MH_EXECUTE`, sha256
  `aa04059ef3f5c7aa74c660d8ea4dea5ab8d1de1eb89ba6f0c26fc462adb8ca01`
- `kernel.json`: 30 components, 7 kernel interfaces, `early_security_initializers = {}`,
  `slide = -0xdcc000`, `sparse_index` present, `prelink_skipped` absent (the prelink ran;
  only `--skip-prelink` staging sets it true), `source_inputs_modified = false`.
- Logs: `out/instantnoodlep/ios-16.5-20F66/instantnoodlep/logs/prelink.log` and
  `prelink.failed.json` is absent.

## Residual gaps

- `emit_prelink.py` records `runtime_qualified`, `loadable`, `abi_qualified` and
  `instruction_relocation_complete` as false in every candidate. The artifact is an
  experimental prelink candidate; hardware boot qualification is the coordinator's step.
- `early_security_init` is the one measured input still missing (above).
- The prelink was produced against the native kernel built from the 56-entry 8796 series;
  rebuilding the native kernel invalidates this candidate.
