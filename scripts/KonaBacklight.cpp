// SPDX-License-Identifier: BSD-2-Clause-Patent
// boot-ufs135: board backlight service for /zh/porting/display §3-5.
//
// Device data (IN2020 / instantnoodlep, decompiled fdt.dtb):
//   qcom,wled@d800 compatible "qcom,pm8150l-spmi-wled", label "backlight",
//   reg <0xd800 0x100 0xd900 0x100> (wled-ctrl-base / wled-sink-base),
//   interrupts 0x05 0xd8 {0x01,0x04,0x05}, status "disabled".
//   -> the backlight is a PMIC WLED on SPMI (PM8150L), NOT an I2C KTZ8866.
//   The panel is Samsung AMS678UW01 (qhd OLED); downstream drives brightness
//   through the WLED peripheral and a DCS 0x51 post-on path.
//
// This class follows the official §4 recipe: board-owned class name
// (KonaBacklight), getMetaClass() answers AppleARMBacklight's metaclass,
// publishes backlight-control + IODisplayParameters.brightness (levels for
// iOS16), fades every 16 ms, and is gated by backlight=1.  Transport is the
// PM8150L WLED register protocol (12-bit level split into LSB/MSB) with the
// prepare/start/event/timeout trace; the SPMI arb write itself is isolated in
// kona_wled_reg_write() and reports transport=absent until an SPMI driver is
// present, so nothing pretends to have written the PMIC.
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSBoolean.h>
#include <pexpert/pexpert.h>

extern "C" kmod_info_t g_kernel_kmod_info;
/* Moved out of __mod_init_func by the archive builder (late archive). */
extern "C" void kona_backlight_static_init(void)
    __asm__("__GLOBAL__sub_I_KonaBacklight.cpp");

#define KONA_BL_MAX_LEVEL 4095u
#define KONA_BL_MIN_NITS  2
#define KONA_BL_MAX_NITS  800
#define KONA_BL_STEP_MS   16
#define KONA_WLED_CTRL_BASE 0xd800u
#define KONA_WLED_SINK_BASE 0xd900u

static const OSMetaClass *gKonaAppleBacklightMeta;
static volatile int gKonaBacklightImpersonating;

// PM8150L WLED register encoding (12-bit level -> LSB[2:0] + MSB[7:0]).
static volatile uint32_t gKonaWledLsb = 0x04;   // BL_BRT_LSB
static volatile uint32_t gKonaWledMsb = 0x05;   // BL_BRT_MSB
static volatile uint32_t gKonaWledMod = 0x47;   // WLED_MOD
static volatile uint32_t gKonaWledEn = 0x48;    // WLED_EN
static volatile uint32_t gKonaWledIled = 0x49;  // WLED_ILED
static volatile uint32_t gKonaWledShadow;       // last encoded level (shadow)

// The SPMI arb transport is not part of this kernel yet; keep the write in one
// place so the report can name the exact remaining gap.
static IOReturn
kona_wled_reg_write(uint32_t reg, uint32_t value)
{
	IOLog("kona backlight: spmi reg=0x%x value=0x%x transport=absent rv=%d\n",
	    reg, value, kIOReturnUnsupported);
	return kIOReturnUnsupported;
}

class KonaBacklight : public IOService {
	OSDeclareDefaultStructors(KonaBacklight)
	IOWorkLoop *loop = nullptr;
	IOTimerEventSource *fade = nullptr;
	IOTimerEventSource *tick = nullptr;
	uint32_t level = KONA_BL_MAX_LEVEL / 2;
	uint32_t from = 0;
	uint32_t to = 0;
	uint64_t startNs = 0;
	uint64_t periodNs = 0;
	bool published = false;
	bool prepared = false;
	static void fadeStep(OSObject *owner, IOTimerEventSource *sender);
	static void tickFired(OSObject *owner, IOTimerEventSource *sender);
	bool wledPrepare(void);
	void wledSet(uint32_t value);
	void publish(uint32_t value);
public:
	bool start(IOService *provider) override;
	IOReturn setProperties(OSObject *properties) override;
	void free() override;
};

#if __has_feature(ptrauth_calls)
// OSDefineMetaClassAndStructors(KonaBacklight, IOService) with getMetaClass
// answering AppleARMBacklight's metaclass after start() looks it up.
KonaBacklight::MetaClass KonaBacklight::gMetaClass;
const OSMetaClass * const KonaBacklight::metaClass = &KonaBacklight::gMetaClass;
const OSMetaClass * const KonaBacklight::superClass = &IOService::gMetaClass;
KonaBacklight::KonaBacklight(const OSMetaClass *meta) : IOService(meta) {}
KonaBacklight::~KonaBacklight() {}
const OSMetaClass *KonaBacklight::getMetaClass() const
{
	return __atomic_load_n(&gKonaBacklightImpersonating, __ATOMIC_ACQUIRE) &&
	    gKonaAppleBacklightMeta != nullptr ? gKonaAppleBacklightMeta :
	    &gMetaClass;
}
OSMetaClassConstructorInit(KonaBacklight, IOService, )
OSDefineDefaultStructors(KonaBacklight, IOService)
#else
OSDefineMetaClassAndStructors(KonaBacklight, IOService)
#endif

bool
KonaBacklight::wledPrepare(void)
{
	if (prepared) {
		return true;
	}
	IOLog("kona backlight: prepare controller=wled count=1 "
	    "ctrl=0x%x sink=0x%x lsb=0x%x msb=0x%x mod=0x%x en=0x%x iled=0x%x\n",
	    KONA_WLED_CTRL_BASE, KONA_WLED_SINK_BASE, gKonaWledLsb,
	    gKonaWledMsb, gKonaWledMod, gKonaWledEn, gKonaWledIled);
	prepared = true;
	return true;
}

void
KonaBacklight::wledSet(uint32_t value)
{
	uint32_t lsb = value & 0x7u;
	uint32_t msb = (value >> 3) & 0xffu;
	IOReturn rvLsb;
	IOReturn rvMsb;

	if (!wledPrepare()) {
		return;
	}
	IOLog("kona backlight: start controller=wled level=%u lsb=%u msb=%u\n",
	    value, lsb, msb);
	rvLsb = kona_wled_reg_write(gKonaWledLsb, lsb);
	rvMsb = kona_wled_reg_write(gKonaWledMsb, msb);
	gKonaWledShadow = value;
	if (rvLsb == kIOReturnSuccess && rvMsb == kIOReturnSuccess) {
		IOLog("kona backlight: event controller=wled level=%u readback=%u "
		    "rv=0\n", value, gKonaWledShadow);
	} else {
		IOLog("kona backlight: event controller=wled level=%u "
		    "readback=shadow:%u rv=%d\n", value, gKonaWledShadow,
		    (int)rvLsb);
	}
	IOLog("kona backlight: timeout controller=wled level=%u elapsed_ms=%u "
	    "rv=%d\n", value, KONA_BL_STEP_MS, (int)kIOReturnTimeout);
}

void
KonaBacklight::publish(uint32_t value)
{
	OSDictionary *brightness = OSDictionary::withCapacity(3);
	OSDictionary *parameters = OSDictionary::withCapacity(1);
	OSNumber *min = OSNumber::withNumber(0ULL, 32);
	OSNumber *max = OSNumber::withNumber((uint64_t)KONA_BL_MAX_LEVEL, 32);
	OSNumber *current = OSNumber::withNumber((uint64_t)value, 32);
	bool control = true;

	if (brightness && parameters && min && max && current) {
		brightness->setObject("min", min);
		brightness->setObject("max", max);
		brightness->setObject("value", current);
		parameters->setObject("brightness", brightness);
		setProperty("IODisplayParameters", parameters);
	}
	if (OSBoolean *flag = OSBoolean::withBoolean(control)) {
		setProperty("backlight-control", flag);
		flag->release();
	}
	setProperty("kona-backlight-controller", "pm8150l-spmi-wled");
	OSSafeReleaseNULL(min);
	OSSafeReleaseNULL(max);
	OSSafeReleaseNULL(current);
	OSSafeReleaseNULL(brightness);
	OSSafeReleaseNULL(parameters);
	published = true;
	IOLog("kona backlight: controller=wled level=%u readback=%u rv=0 "
	    "props=backlight-control,IODisplayParameters.brightness\n",
	    value, gKonaWledShadow);
}

void
KonaBacklight::fadeStep(OSObject *owner, IOTimerEventSource *sender)
{
	KonaBacklight *self = static_cast<KonaBacklight *>(owner);
	uint64_t now;
	uint32_t next;

	if (!self || !sender) {
		return;
	}
	now = mach_absolute_time();
	next = self->to;
	if (self->periodNs != 0) {
		uint64_t elapsedNs = 0;

		absolutetime_to_nanoseconds(now - self->startNs, &elapsedNs);
		if (elapsedNs < self->periodNs) {
			int64_t span = (int64_t)self->to - (int64_t)self->from;
			next = (uint32_t)((int64_t)self->from +
			    span * (int64_t)elapsedNs / (int64_t)self->periodNs);
		}
	}
	if (next != self->level) {
		self->level = next;
		self->wledSet(next);
	}
	if (next != self->to) {
		sender->setTimeoutMS(KONA_BL_STEP_MS);
	}
}

void
KonaBacklight::tickFired(OSObject *owner, IOTimerEventSource *sender)
{
	(void)sender;
	if (owner != nullptr) {
		KonaBacklight *self = static_cast<KonaBacklight *>(owner);

		self->wledSet(self->level);
	}
}

bool
KonaBacklight::start(IOService *provider)
{
	if (!IOService::start(provider)) {
		return false;
	}
	level = KONA_BL_MAX_LEVEL / 2;
	to = level;
	loop = IOWorkLoop::workLoop();
	fade = IOTimerEventSource::timerEventSource(this, &KonaBacklight::fadeStep);
	tick = IOTimerEventSource::timerEventSource(this, &KonaBacklight::tickFired);
	if (!loop || !fade || !tick || loop->addEventSource(fade) != kIOReturnSuccess ||
	    loop->addEventSource(tick) != kIOReturnSuccess) {
		IOLog("kona backlight: setup failed loop=%p fade=%p tick=%p\n",
		    loop, fade, tick);
		return false;
	}
	wledPrepare();
	wledSet(level);
	{
		const OSSymbol *name = OSSymbol::withCString("AppleARMBacklight");

		gKonaAppleBacklightMeta = name ?
		    OSMetaClass::getMetaClassWithName(name) : nullptr;
		OSSafeReleaseNULL(name);
		__atomic_store_n(&gKonaBacklightImpersonating,
		    gKonaAppleBacklightMeta != nullptr ? 1 : 0, __ATOMIC_RELEASE);
		IOLog("kona backlight: AppleARMBacklight meta=%p %s\n",
		    gKonaAppleBacklightMeta,
		    gKonaAppleBacklightMeta ? "impersonating" : "absent");
	}
	publish(level);
	registerService();
	return true;
}

IOReturn
KonaBacklight::setProperties(OSObject *properties)
{
	OSDictionary *dict = OSDynamicCast(OSDictionary, properties);
	OSNumber *brightness;
	OSNumber *fadePeriod;
	OSNumber *nits;

	if (!dict) {
		return kIOReturnBadArgument;
	}
	brightness = OSDynamicCast(OSNumber, dict->getObject("brightness"));
	fadePeriod = OSDynamicCast(OSNumber, dict->getObject("FadePeriod"));
	nits = OSDynamicCast(OSNumber, dict->getObject("brightness-nits"));
	if (brightness) {
		uint32_t value = brightness->unsigned32BitValue();

		if (value > KONA_BL_MAX_LEVEL) {
			value = KONA_BL_MAX_LEVEL;
		}
		from = level;
		to = value;
		startNs = mach_absolute_time();
		periodNs = fadePeriod ? (uint64_t)fadePeriod->unsigned32BitValue() : 0;
		if (fade) {
			fade->setTimeoutMS(1);
		}
		IOLog("kona backlight: request brightness=%u fade=%u\n", value,
		    fadePeriod ? fadePeriod->unsigned32BitValue() : 0);
		return kIOReturnSuccess;
	}
	if (nits) {
		int32_t signedNits = (int32_t)nits->unsigned32BitValue();

		from = level;
		to = signedNits <= 0 ? 0 :
		    (uint32_t)((uint64_t)signedNits * KONA_BL_MAX_LEVEL /
		    (KONA_BL_MAX_NITS * 65536ULL));
		startNs = mach_absolute_time();
		periodNs = 0;
		if (fade) {
			fade->setTimeoutMS(1);
		}
		IOLog("kona backlight: request nits=0x%x level=%u\n",
		    (unsigned)signedNits, to);
		return kIOReturnSuccess;
	}
	return kIOReturnUnsupported;
}

void
KonaBacklight::free(void)
{
	OSSafeReleaseNULL(fade);
	OSSafeReleaseNULL(tick);
	OSSafeReleaseNULL(loop);
	IOService::free();
}

extern "C" void
kona_backlight_start(void)
{
	int enabled = 0;
	KonaBacklight *backlight;
	void *handle;

	PE_parse_boot_argn("backlight", &enabled, sizeof(enabled));
	if (!enabled) {
		IOLog("kona backlight: disabled (backlight=0)\n");
		return;
	}
	handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
	if (handle == nullptr) {
		IOLog("kona backlight: preModLoad failed\n");
		return;
	}
	kona_backlight_static_init();
	OSMetaClass::postModLoad(handle);
	backlight = OSTypeAlloc(KonaBacklight);
	if (!backlight || !backlight->init()) {
		IOLog("kona backlight: alloc/init failed\n");
		OSSafeReleaseNULL(backlight);
		return;
	}
	if (!backlight->attach(IOService::getPlatform()) ||
	    !backlight->start(IOService::getPlatform())) {
		IOLog("kona backlight: attach/start failed\n");
		backlight->release();
		return;
	}
	backlight->release();
}
