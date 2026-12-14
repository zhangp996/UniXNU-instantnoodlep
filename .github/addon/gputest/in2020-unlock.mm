// SPDX-License-Identifier: MIT
//
// in2020-unlock: a finite request to the original iOS 16.5 SpringBoardServices lock-screen
// service, following chenmingjie1/UniXNU-odin host-input/host_ui_unlock.c:
// dlopen SpringBoardServices, alloc/init SBSLockScreenService and SBSUnlockOptions, call
// -requestPasscodeUnlockUIWithOptions:withCompletion: once, print the completion success
// value, and give the UI up to 300 s before the watchdog exits.
//
// This is not proof of an unlocked desktop: the callback only says SpringBoard accepted
// the request. The process also prints whether SpringBoard is alive at start so the
// serial log distinguishes "no SpringBoard" from "request refused".
//
// Every line starts with "[in2020-unlock] " and the output goes to /dev/console (the USB
// CDC serial console), because /var/log is not readable on the device.
// Exit codes: 0 completion success, 2 API missing / dlopen failed, 3 completion failure
// or 300 s timeout, 4 service init failed.

#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef void *id;
typedef void *Class;
typedef void *SEL;

extern "C" {
extern id objc_getClass(const char *);
extern SEL sel_registerName(const char *);
extern void objc_msgSend(void);
extern void *class_getInstanceMethod(Class, SEL);
}

static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    printf("[in2020-unlock] %s\n", line);
    fflush(stdout);
}

static void console_output(void) {
    const int fd = open("/dev/console", O_WRONLY | O_NOCTTY);
    if (fd >= 0) {
        dup2(fd, STDOUT_FILENO);
        dup2(fd, STDERR_FILENO);
        if (fd > STDERR_FILENO) close(fd);
    }
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
}

// Is the process that owns the lock screen alive? A missing SpringBoard explains a refused
// request better than the completion value alone. libproc is private on iOS, so resolve it
// with dlsym instead of a link-time dependency.
static void springboard_status(void) {
    typedef int (*ProcList)(void *, int);
    typedef int (*ProcName)(int, char *, int);
    ProcList list = reinterpret_cast<ProcList>(dlsym(RTLD_DEFAULT, "proc_listallpids"));
    ProcName name = reinterpret_cast<ProcName>(dlsym(RTLD_DEFAULT, "proc_name"));
    if (!list || !name) {
        out("springboard: liveness API unavailable (libproc symbols not exported)");
        return;
    }
    int pids[2048] = {};
    const int count = list(pids, static_cast<int>(sizeof pids));
    int found = 0;
    int first = 0;
    for (int i = 0; i < count && i < 2048; i++) {
        if (pids[i] <= 0) continue;
        char comm[64] = {};
        if (name(pids[i], comm, sizeof comm) <= 0) continue;
        if (strcmp(comm, "SpringBoard") == 0) {
            if (found == 0) first = pids[i];
            found++;
        }
    }
    out("springboard: %s (%d process(es), first pid %d)", found ? "alive" : "not found",
        found, first);
}

int main(void) {
    console_output();
    out("start pid=%d uid=%d", static_cast<int>(getpid()),
        static_cast<int>(geteuid()));
    springboard_status();
    out("ui: this requests the original passcode-unlock UI once; if the screen is still "
        "locked, watch the device, and do not read a success callback as an unlocked "
        "desktop");
    out("loading original SpringBoardServices (SBSLockScreenService)");
    if (!dlopen("/System/Library/PrivateFrameworks/SpringBoardServices.framework/"
                "SpringBoardServices", RTLD_NOW)) {
        out("SpringBoardServices load failed: %s", dlerror() ? dlerror() : "unknown");
        out("done rc=2");
        return 2;
    }
    Class serviceClass = objc_getClass("SBSLockScreenService");
    Class optionsClass = objc_getClass("SBSUnlockOptions");
    SEL selector = sel_registerName("requestPasscodeUnlockUIWithOptions:withCompletion:");
    if (!serviceClass || !optionsClass || !class_getInstanceMethod(serviceClass, selector)) {
        out("exact SBS classes/method missing (class=%p options=%p selector=%p)",
            serviceClass, optionsClass, selector);
        out("done rc=2");
        return 2;
    }
    id service = ((id (*)(id, SEL))objc_msgSend)(
        ((id (*)(id, SEL))objc_msgSend)(serviceClass, sel_registerName("alloc")),
        sel_registerName("init"));
    id options = ((id (*)(id, SEL))objc_msgSend)(
        ((id (*)(id, SEL))objc_msgSend)(optionsClass, sel_registerName("alloc")),
        sel_registerName("init"));
    if (!service || !options) {
        out("SBS service/options initialization failed");
        out("done rc=4");
        return 4;
    }
    out("requesting passcode-unlock UI once");
    ((void (*)(id, SEL, id, void (^)(unsigned char)))objc_msgSend)(
        service, selector, options, ^(unsigned char success) {
            out("completion success=%u (request accepted, not proof of desktop)", success);
            out("done rc=%d", success ? 0 : 3);
            exit(success ? 0 : 3);
        });

    // Watchdog: no callback within 300 s means SpringBoard did not answer the request.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300LL * NSEC_PER_SEC),
                   dispatch_get_main_queue(), ^{
                       out("timeout: no completion within 300 s (requests 1)");
                       out("done rc=3");
                       exit(3);
                   });
    dispatch_main();
    return 0;
}
