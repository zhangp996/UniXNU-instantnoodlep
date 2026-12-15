/*
 * hackios-inject-sb-min.c: minimal display/activation-only SpringBoard port of
 * hackios userland inject_sb.c (iOS 16.5 20F66 / iPhone10,3 shared cache).
 *
 * Included:
 *   - SBLockdownManager -_setupActivationState: mark activated (state=2)
 *   - SBSetupManager -_setSetupRequiredReason: force 0 (no setup assistant)
 *   - unlock after 10s (autounlock=0 opts out), source 24, log to stderr
 * Excluded: HID/touch, media, cellular/status bar, tweaks, battery, snapshot,
 * vibrancy, poster switcher, layer dump, long-press hooks.
 *
 * Build target: /System/Library/Extensions/libhackios-sb.dylib (arm64, iOS 16.5,
 * ad-hoc signed, 4K pages); inject into SpringBoard (plist DYLD_INSERT_LIBRARIES
 * or LC_LOAD_DYLIB re-sign), owner-trust cdhash, and add exact SpringBoard
 * launch-constraint allow under hackios-gles=1.
 */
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

static void
say(const char *format, ...)
{
	char line[512];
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
setup_activation_state(id self, SEL selector)
{
	(void)selector;
	int *state = (int *)((char *)self + 8);
	int previous = *state;

	*state = 2;
	say("hackios-sb: activation state %d -> 2\n", previous);
}

static void (*original_set_setup_required_reason)(id self, SEL selector, long reason);

static void
set_setup_required_reason(id self, SEL selector, long reason)
{
	if (reason != 0) {
		say("hackios-sb: setup assistant reason %ld -> 0\n", reason);
	}
	if (original_set_setup_required_reason) {
		original_set_setup_required_reason(self, selector, 0);
	}
}

static void
unlock(void)
{
	Class cls = objc_getClass("SBLockScreenManager");
	SEL shared = sel_registerName("sharedInstance");
	SEL locked = sel_registerName("isUILocked");
	SEL unlock_ui = sel_registerName("unlockUIFromSource:withOptions:");
	id manager;

	if (cls == NULL || class_getClassMethod(cls, shared) == NULL ||
	    class_getInstanceMethod(cls, locked) == NULL ||
	    class_getInstanceMethod(cls, unlock_ui) == NULL) {
		say("hackios-sb: unlock: SBLockScreenManager not ready\n");
		return;
	}
	manager = ((id (*)(Class, SEL))objc_msgSend)(cls, shared);
	if (manager == NULL) {
		say("hackios-sb: unlock: no lock screen manager yet\n");
	} else if (!((BOOL (*)(id, SEL))objc_msgSend)(manager, locked)) {
		say("hackios-sb: unlock: not locked\n");
	} else {
		BOOL done = ((BOOL (*)(id, SEL, long, id))objc_msgSend)(manager,
		    unlock_ui, UNLOCK_SOURCE_COVER_SHEET, NULL);
		say("hackios-sb: unlock: asked, answer %d\n", done);
	}
}

__attribute__((constructor))
static void
hackios_sb_init(void)
{
	const char *name = getprogname();
	size_t length = 0;
	const void *cache;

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
	{
		char args[1024] = "";
		size_t size = sizeof(args) - 1;
		const char *arg = NULL;

		if (sysctlbyname("kern.bootargs", args, &size, NULL, 0) == 0) {
			arg = strstr(args, "autounlock=0");
		}
		if (arg != NULL && (arg == args || arg[-1] == ' ')) {
			say("hackios-sb: autounlock=0, lock screen stays\n");
			return;
		}
	}
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC),
	    dispatch_get_main_queue(), ^{ unlock(); });
}
