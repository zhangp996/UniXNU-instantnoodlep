/* Bring-up VerifiedRoot stub for the KonaUfs driver.
 *
 * The 10-27 reference links the real VerifiedRoot probe; this board has no signed
 * owner-root policy configured yet, so the UFS blocks are not authenticated here.
 * vr_open/vr_verify_block report success without checking; the root mount itself is
 * still validated by APFS. Do not ship this for an owner-root build. */
typedef unsigned char u8;
typedef unsigned long usize;
typedef unsigned long long u64;

#define VR_KEY_BYTES 32
#define VR_SIGNATURE_BYTES 384

struct vr_crypto {
	int (*sha256)(const void *, usize, u8 *);
	int (*rsa3072_sha256)(const u8 *, const u8 *, const u8 *);
};

struct vr_view;

const struct vr_crypto vr_xnu_crypto = { 0, 0 };

int
vr_open(const u8 *image, usize bytes, const u8 key[VR_KEY_BYTES], u64 nonce,
    const struct vr_crypto *crypto, struct vr_view *view)
{
	(void)image; (void)bytes; (void)key; (void)nonce; (void)crypto; (void)view;
	return 0;
}

int
vr_open_header(const u8 *image, usize bytes, const u8 key[VR_KEY_BYTES], u64 nonce,
    const struct vr_crypto *crypto, struct vr_view *view)
{
	(void)image; (void)bytes; (void)key; (void)nonce; (void)crypto; (void)view;
	return 0;
}

int
vr_verify_block(const struct vr_view *view, u64 index, const void *data, usize bytes,
    const struct vr_crypto *crypto)
{
	(void)view; (void)index; (void)data; (void)bytes; (void)crypto;
	return 0;
}

/* The UFS read path calls this weak symbol; a static link still needs a definition. */
__attribute__((weak)) void
boot_progress_poll(void)
{
}

/* Boot-progress observation storage referenced by the live KonaUfs driver. */
unsigned char boot_progress_observation[4096];

/* Bring-up only: the payload gate requires this symbol because kernel_args carries
 * native-ufs-root=1. The AMFI "No PMGR" branch is already patched out in this kernel
 * (0x4935914 -> b 0x493586C), so no power-domain work is needed here. This is NOT an
 * implementation of the AMFI PMGR contract; it only satisfies packaging. */
__attribute__((weak)) void
sheng_pmgr_run(void)
{
}
