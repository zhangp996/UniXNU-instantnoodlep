/*
 * hackios-inject-sb-min.c (v3, ufs292): display/activation minimal SpringBoard
 * inject: SBLockdownManager activation state=2, SBSetupManager setup reason=0,
 * snapshot output JPEG/PNG, vibrancy plain fallback, UIScreen geometry/state
 * logs, lock-screen wait/unlock timing. iOS 16.5 20F66 iPhone10,3.
 */
#include <CoreFoundation/CoreFoundation.h>
#include <UIKit/UIKit.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <dispatch/dispatch.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>

extern const void *_dyld_get_shared_cache_range(size_t *length);

#define CACHE_BASE 0x180000000UL
#define UNLOCK_SOURCE_COVER_SHEET 24

static uintptr_t slide;
static int autounlock_disabled;
static unsigned unlock_attempts;

static void
say(const char *format, ...)
{
	char line[768];
	va_list ap;
	int n;

	va_start(ap, format);
	n = vsnprintf(line, sizeof(line), format, ap);
	va_end(ap);
	if (n > 0) {
		(void)write(2, line, (size_t)(n > (int)sizeof(line) - 1 ? (int)sizeof(line) - 1 : n));
	}
}

static IMP
replace_method_of_kind(char kind, const char *class_name, const char *selector,
    uintptr_t expected, IMP replacement)
{
	Class cls = objc_getClass(class_name);
	Method method = cls == NULL ? NULL : kind == '+' ?
	    class_getClassMethod(cls, sel_registerName(selector)) :
	    class_getInstanceMethod(cls, sel_registerName(selector));
	IMP original = method ? method_getImplementation(method) : NULL;

	if (original == NULL || (uintptr_t)original != expected + slide) {
		say("hackios-sb: %c[%s %s]: found %#lx, expected %#lx; left alone\n",
		    kind, class_name, selector,
		    original ? (uintptr_t)original - slide : 0, expected);
		return NULL;
	}
	method_setImplementation(method, replacement);
	say("hackios-sb: %c[%s %s] installed (impl=%#lx)\n", kind, class_name,
	    selector, expected);
	return original;
}

static void
log_screen(const char *tag)
{
	Class cls = objc_getClass("UIScreen");
	id screen;
	CGPoint origin = {0, 0}, n_origin = {0, 0};
	CGSize size = {0, 0}, n_size = {0, 0};
	double scale = 0;

	if (cls == NULL) {
		say("hackios-sb: screen %s: UIScreen class absent\n", tag);
		return;
	}
	@try {
		SEL main_sel = sel_registerName("mainScreen");
		if (!class_getClassMethod(cls, main_sel)) {
			say("hackios-sb: screen %s: UIScreen mainScreen selector absent\n", tag);
			return;
		}
		screen = ((id (*)(id, SEL))objc_msgSend)((id)cls, main_sel);
		if (screen == NULL) {
			say("hackios-sb: screen %s: mainScreen nil (deferred, skipping)\n", tag);
			return;
		}
		if (class_getInstanceMethod(object_getClass(screen), sel_registerName("bounds"))) {
			CGRect b = ((CGRect (*)(id, SEL))objc_msgSend)(screen, sel_registerName("bounds"));
			origin = b.origin; size = b.size;
		}
		if (class_getInstanceMethod(object_getClass(screen), sel_registerName("nativeBounds"))) {
			CGRect nb = ((CGRect (*)(id, SEL))objc_msgSend)(screen, sel_registerName("nativeBounds"));
			n_origin = nb.origin; n_size = nb.size;
		}
		if (class_getInstanceMethod(object_getClass(screen), sel_registerName("scale"))) {
			scale = ((double (*)(id, SEL))objc_msgSend)(screen, sel_registerName("scale"));
		}
	} @catch (id exception) {
		say("hackios-sb: screen %s: exception while reading UIScreen; skipped\n", tag);
		return;
	}
	say("hackios-sb: screen %s bounds=%.1fx%.1f native=%.1fx%.1f scale=%.2f origin=%.1f,%.1f norigin=%.1f,%.1f\n",
	    tag, size.width, size.height, n_size.width, n_size.height, scale,
	    origin.x, origin.y, n_origin.x, n_origin.y);
}

static void
setup_activation_state(id self, SEL selector)
{
	(void)selector;
	int *state = (int *)((char *)self + 8);
	int previous = *state;

	say("hackios-sb: SBLockdownManager _setupActivationState CALLED prev=%d\n", previous);
	*state = 2;
	say("hackios-sb: activation state %d -> 2\n", previous);
}

static void (*original_set_setup_required_reason)(id self, SEL selector, long reason);

static void
set_setup_required_reason(id self, SEL selector, long reason)
{
	say("hackios-sb: SBSetupManager _setSetupRequiredReason CALLED reason=%ld -> 0\n", reason);
	if (original_set_setup_required_reason) {
		original_set_setup_required_reason(self, selector, 0);
	}
}

static long
snapshot_output_format(__unused id self, __unused SEL selector, id snapshot)
{
	SEL opaque = sel_registerName("isImageOpaque");
	long format = 0;

	if (snapshot != NULL && class_getInstanceMethod(object_getClass(snapshot), opaque) != NULL &&
	    ((BOOL (*)(id, SEL))objc_msgSend)(snapshot, opaque)) {
		format = 3;     /* JPEG */
	}
	say("hackios-sb: snapshot format requested -> %ld (%s)\n", format, format == 3 ? "JPEG" : "PNG");
	return format;
}

static void
unlock_state_log(const char *tag)
{
	Class cls = objc_getClass("SBLockScreenManager");
	SEL shared = sel_registerName("sharedInstance");
	SEL locked_sel = sel_registerName("isUILocked");
	id manager;

	if (cls == NULL || class_getClassMethod(cls, shared) == NULL ||
	    class_getInstanceMethod(cls, locked_sel) == NULL) {
		say("hackios-sb: unlock_state %s: SBLockScreenManager not ready\n", tag);
		return;
	}
	@try {
		manager = ((id (*)(id, SEL))objc_msgSend)(cls, shared);
		if (manager == NULL) {
			say("hackios-sb: unlock_state %s: manager nil\n", tag);
			return;
		}
		say("hackios-sb: unlock_state %s: isUILocked=%d\n", tag,
		    ((BOOL (*)(id, SEL))objc_msgSend)(manager, locked_sel) ? 1 : 0);
	} @catch (id exception) {
		say("hackios-sb: unlock_state %s: exception; skipped\n", tag);
	}
}

static void unlock_attempt(unsigned attempt);

static void
schedule_unlock_attempt(unsigned attempt)
{
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1 * NSEC_PER_SEC),
	    dispatch_get_main_queue(), ^{ unlock_attempt(attempt); });
}

static void
unlock_attempt(unsigned attempt)
{
	Class cls = objc_getClass("SBLockScreenManager");
	SEL shared = sel_registerName("sharedInstance");
	SEL locked_sel = sel_registerName("isUILocked");
	SEL unlock_ui = sel_registerName("unlockUIFromSource:withOptions:");
	id manager;
	BOOL locked;

	if (cls == NULL || class_getClassMethod(cls, shared) == NULL ||
	    class_getInstanceMethod(cls, locked_sel) == NULL ||
	    class_getInstanceMethod(cls, unlock_ui) == NULL) {
		if (attempt < 4) say("hackios-sb: unlock attempt=%u: SBLockScreenManager not ready\n", attempt);
	} else {
		manager = ((id (*)(id, SEL))objc_msgSend)(cls, shared);
		if (manager == NULL) {
			if (attempt < 4) say("hackios-sb: unlock attempt=%u: manager nil\n", attempt);
		} else {
			@try {
				locked = ((BOOL (*)(id, SEL))objc_msgSend)(manager, locked_sel);
				if (attempt < 6 || (attempt % 10) == 0) {
					say("hackios-sb: unlock attempt=%u locked=%d\n", attempt, locked ? 1 : 0);
				}
				if (locked) {
					BOOL done = ((BOOL (*)(id, SEL, long, id))objc_msgSend)(manager,
					    unlock_ui, UNLOCK_SOURCE_COVER_SHEET, NULL);
					say("hackios-sb: unlock: asked, answer %d\n", done);
					if (done) {
						say("hackios-sb: unlock done attempt=%u\n", attempt);
						return;
					}
				}
			} @catch (id exception) {
				if (attempt < 6) say("hackios-sb: unlock attempt=%u exception; retry\n", attempt);
			}
		}
	}
	if (attempt < 120) {
		schedule_unlock_attempt(attempt + 1);
	} else {
		say("hackios-sb: unlock gave up after %u attempts\n", attempt);
	}
}

__attribute__((constructor))
static void
hackios_sb_init(void)
{
	const char *name = getprogname();
	size_t length = 0;
	const void *cache;
	char args[1024] = "";
	size_t size = sizeof(args) - 1;

	printf("hackios-sb: loaded pid %d name %s\n", getpid(), name ? name : "?");
	fflush(stdout);
	if (name == NULL || strcmp(name, "SpringBoard") != 0) {
		return;
	}
	cache = _dyld_get_shared_cache_range(&length);
	if (cache == NULL) {
		say("hackios-sb: no shared cache range\n");
		return;
	}
	slide = (uintptr_t)cache - CACHE_BASE;
	say("hackios-sb: init pid=%d shared-cache base=%p slide=%#lx\n", getpid(),
	    cache, (unsigned long)slide);
	replace_method_of_kind('-', "SBLockdownManager", "_setupActivationState",
	    0x1c4bc8dfcUL, (IMP)setup_activation_state);
	original_set_setup_required_reason = (void (*)(id, SEL, long))
	    replace_method_of_kind('-', "SBSetupManager", "_setSetupRequiredReason:",
	    0x1c4cdd3a4UL, (IMP)set_setup_required_reason);
	replace_method_of_kind('+', "XBApplicationSnapshotManifestImpl",
	    "_outputFormatForSnapshot:", 0x1f1c91480UL, (IMP)snapshot_output_format);
	CFPreferencesSetAppValue(CFSTR("BSUIVibrancyEffectViewDisabled"),
	    kCFBooleanTrue, kCFPreferencesCurrentApplication);
	say("hackios-sb: BSUIVibrancyEffectViewDisabled=YES (plain vibrancy fallback)\n");
	if (sysctlbyname("kern.bootargs", args, &size, NULL, 0) == 0 &&
	    strstr(args, "autounlock=0") != NULL) {
		autounlock_disabled = 1;
	}
	if (autounlock_disabled) {
		say("hackios-sb: autounlock=0, lock screen stays\n");
	} else {
		dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC),
		    dispatch_get_main_queue(), ^{ unlock_attempt(0); });
	}
	/* All UIKit/SBLockScreenManager queries are deferred to the main queue;
	 * the constructor must not call UIScreen mainScreen or UIKit. */
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC),
	    dispatch_get_main_queue(), ^{
		log_screen("t+5s");
		unlock_state_log("t+5s");
	});
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC),
	    dispatch_get_main_queue(), ^{
		log_screen("t+10s");
		unlock_state_log("t+10s");
	});
}
