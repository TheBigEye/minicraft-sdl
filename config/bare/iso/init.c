/*
 * init.c - the initramfs init for the bootable Linux ISO.
 *
 * The ISO ships a single shared initramfs carrying both statically linked
 * builds of the game:
 *
 *   /usr/bin/minicraft-x86_64   (64-bit ELF, for x86_64 kernels)
 *   /usr/bin/minicraft-i686     (32-bit ELF, for i686 kernels)
 *
 * This init binary itself is built statically for i686 (32-bit), so it runs
 * under both the i686 kernel (natively) and the x86_64 kernel (via
 * CONFIG_IA32_EMULATION). At boot it:
 *
 *   * mounts /dev (devtmpfs), /proc (procfs) and /sys (sysfs);
 *   * waits briefly for /dev/fb0 and /dev/input/event* (USB HID enumeration);
 *   * inspects uname().machine to pick the 64-bit or 32-bit game binary;
 *   * scans /dev/input/event* and exports SDL_EVDEV_DEVICES (no libudev);
 *   * launches the game as a child process and powers off cleanly when the
 *     game exits (avoiding a PID 1 exit kernel panic).
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/ioctl.h>
#include <sys/reboot.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <linux/reboot.h>
#include <linux/input.h>

#ifndef MINICRAFT_BIN_64
#define MINICRAFT_BIN_64 "/usr/bin/minicraft-x86_64"
#endif

#ifndef MINICRAFT_BIN_32
#define MINICRAFT_BIN_32 "/usr/bin/minicraft-i686"
#endif

#define BITS_PER_ULONG (sizeof(unsigned long) * 8u)

/* write(2) is declared with warn_unused_result, and -Werror turns an
 * ignored return value into a build failure. There is no sensible recovery
 * when the console fd is broken, so the value is consumed explicitly. */
static void xwrite(int fd, const char *s, size_t n) {
    if (write(fd, s, n) < 0) {
        /* The only alternative output would be the same broken fd. */
    }
}

static void say(const char *s) {
    xwrite(STDOUT_FILENO, s, strlen(s));
    xwrite(STDOUT_FILENO, "\n", 1);
}

/*
 * Mirror the framebuffer console to a serial port, for the console=ttyS0 case.
 *
 * Runs as a forked child so the init never waits on it. It polls the console
 * device and copies whatever has been written there to the port. The child is
 * best-effort: if anything fails it simply exits, and the console is never
 * touched - which is the whole point, since the previous code redirected the
 * game's own stderr into the port and lost it on machines without one.
 */
static void md_clone_to_serial(int ser_fd) {
    pid_t pid = fork();

    if (pid != 0) {
        return;   /* parent, or fork failed: do not hold up the boot */
    }

    /* Child: no controlling terminal of its own, and it must never outlive
     * the parent unexpectedly. */
    (void) setsid();

    for (;;) {
        char buf[512];
        int con = open("/dev/console", O_RDONLY | O_NONBLOCK | O_NOCTTY);
        ssize_t n;

        if (con < 0) {
            usleep(200000);
            continue;
        }

        n = read(con, buf, sizeof buf);
        close(con);

        if (n > 0) {
            ssize_t off = 0;

            while (off < n) {
                ssize_t w = write(ser_fd, buf + off, (size_t) (n - off));

                if (w <= 0) {
                    break;
                }
                off += w;
            }
        } else {
            usleep(200000);
        }
    }
}


static void ensure_mount(const char *src, const char *target,
                         const char *fstype, mode_t mode, const char *opts,
                         const char *probe) {
    if (probe && access(probe, F_OK) == 0) {
        return;
    }
    mkdir(target, mode);
    if (mount(src, target, fstype, 0, opts) != 0 && errno != EBUSY) {
        char msg[160];
        snprintf(msg, sizeof msg, "warn: could not mount %s on %s: %s",
                 fstype, target, strerror(errno));
        say(msg);
    }
}

static void read_cmdline(char *buf, size_t len) {
    int fd;
    ssize_t n;

    buf[0] = '\0';
    fd = open("/proc/cmdline", O_RDONLY);
    if (fd < 0) {
        return;
    }
    n = read(fd, buf, len - 1);
    close(fd);
    if (n > 0) {
        buf[n] = '\0';
    }
}

/* Extract the whitespace-delimited value of `key=` from the kernel cmdline. */
static int cmdline_opt(const char *cmdline, const char *key,
                       char *out, size_t out_len) {
    size_t klen = strlen(key);
    const char *p = cmdline;

    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\n') {
            p++;
        }
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            const char *v = p + klen + 1;
            size_t i = 0;
            while (v[i] && v[i] != ' ' && v[i] != '\t' && v[i] != '\n'
                   && i + 1 < out_len) {
                out[i] = v[i];
                i++;
            }
            out[i] = '\0';
            return i > 0;
        }
        while (*p && *p != ' ' && *p != '\t' && *p != '\n') {
            p++;
        }
    }
    return 0;
}

/* The ISO kernel and the static SDL2 are both built without libudev, so
 * SDL's evdev layer (src/core/linux/SDL_evdev.c) takes its "no udev" branch:
 * the ONLY way it learns about input devices is the SDL_EVDEV_DEVICES
 * environment variable, a comma-separated list of "class:path" pairs.
 *
 * Scan /dev/input for every event* node, query the supported event types
 * (EVIOCGBIT(0, ...)) and register the device with the matching SDL_UDEV
 * device class (src/core/linux/SDL_evdev_capabilities.h):
 *     0x0001 = mouse    (relative axes, e.g. PS/2 AUX or USB mouse)
 *     0x0002 = keyboard (keys, e.g. PS/2 KBD or USB keyboard)
 *
 * Uses BITS_PER_ULONG so the bitmap indexing is exact on both 32-bit i686
 * and 64-bit x86_64 (including compat ioctl under IA32_EMULATION). */
#define MC_UDEV_MOUSE    0x0001
#define MC_UDEV_KEYBOARD 0x0002

static const char *scan_input_devices(int verbose) {
    static char buf[4096];
    DIR *d;
    struct dirent *e;
    size_t off = 0;
    int nodes = 0;

    buf[0] = '\0';
    d = opendir("/dev/input");
    if (!d) {
        if (verbose) {
            say("  (scan: /dev/input missing)");
        }
        return NULL;
    }
    while ((e = readdir(d)) != 0) {
        char path[280];
        unsigned long evbit[(EV_MAX + BITS_PER_ULONG) / BITS_PER_ULONG];
        int fd;
        int cls = 0;

        if (strncmp(e->d_name, "event", 5) != 0) {
            continue;
        }
        if (strlen(e->d_name) > 200) {
            continue;
        }
        nodes++;
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) {
            continue;
        }
        memset(evbit, 0, sizeof evbit);
        if (ioctl(fd, EVIOCGBIT(0, sizeof evbit), evbit) >= 0) {
            if ((evbit[EV_KEY / BITS_PER_ULONG] >> (EV_KEY % BITS_PER_ULONG)) & 1ul) {
                cls |= MC_UDEV_KEYBOARD;
            }
            if ((evbit[EV_REL / BITS_PER_ULONG] >> (EV_REL % BITS_PER_ULONG)) & 1ul) {
                cls |= MC_UDEV_MOUSE;
            }
        }
        close(fd);
        if (verbose) {
            char dbg[320];
            snprintf(dbg, sizeof dbg, "  (scan: %s -> class %x)", path,
                     (unsigned) cls);
            say(dbg);
        }
        if (cls == 0 || off >= sizeof buf - 96) {
            continue;
        }
        off += (size_t) snprintf(buf + off, sizeof buf - off,
                                 "%x:%s,", (unsigned) cls, path);
    }
    closedir(d);

    if (off == 0) {
        if (verbose) {
            char dbg[96];
            snprintf(dbg, sizeof dbg,
                     "  (scan: no usable device among %d event node(s))", nodes);
            say(dbg);
        }
        return NULL;
    }
    buf[off - 1] = '\0';
    return buf;
}

/* Pick the 64-bit or 32-bit game binary according to the running kernel's
 * architecture (uname().machine), with an optional minicraft_arch= override
 * on the kernel command line and safe fallback to the 32-bit binary. */
static const char *pick_minicraft_bin(const char *arch_override,
                                      char *detected, size_t detected_len) {
    struct utsname u;
    const char *machine = "i686";

    if (uname(&u) == 0 && u.machine[0]) {
        machine = u.machine;
    }
    snprintf(detected, detected_len, "%s", machine);

    if (arch_override && arch_override[0]) {
        machine = arch_override;
    }

    if (strcmp(machine, "x86_64") == 0 || strcmp(machine, "amd64") == 0
        || strcmp(machine, "x86-64") == 0 || strcmp(machine, "64") == 0) {
        if (access(MINICRAFT_BIN_64, X_OK) == 0) {
            return MINICRAFT_BIN_64;
        }
        say("warn: " MINICRAFT_BIN_64 " unavailable, falling back to 32-bit");
    }
    return MINICRAFT_BIN_32;
}

static void poweroff_forever(void) {
    say("minicraft iso: powering off");
    sync();
    reboot(LINUX_REBOOT_CMD_POWER_OFF);
    for (;;) {
        pause();
    }
}

int main(int argc, char **argv) {
    char cmdline[1024];
    char rot_val[16] = {0};
    char arch_override[32] = {0};
    char detected_arch[128] = {0};
    char devdevs_env[4480] = {0};
    char rot_env[32] = {0};
    const char *evdevs = NULL;
    const char *game_bin;
    int i;

    (void) argc;
    (void) argv;

    /* Mount core virtual filesystems FIRST: the initramfs root is not a
     * block root, so the kernel skips prepare_namespace() and leaves /dev,
     * /proc and /sys unmounted. */
    ensure_mount("devtmpfs", "/dev", "devtmpfs", 0755, "mode=0755,size=8M",
                 "/dev/null");
    ensure_mount("proc", "/proc", "proc", 0555, NULL, "/proc/cmdline");
    ensure_mount("sysfs", "/sys", "sysfs", 0555, NULL, "/sys/class");

    read_cmdline(cmdline, sizeof cmdline);

    /* Attach /dev/console as our controlling terminal. */
    if (setsid() >= 0) {
        int tty = open("/dev/console", O_RDWR);
        if (tty >= 0) {
            dup2(tty, STDIN_FILENO);
            dup2(tty, STDOUT_FILENO);
            dup2(tty, STDERR_FILENO);
            if (tty > STDERR_FILENO) {
                close(tty);
            }
        }
    }

    /*
     * When serial console logging is requested on the kernel command line
     * (e.g. QEMU -serial stdio with console=ttyS0), add the serial port as a
     * second destination for diagnostics.
     *
     * This used to dup2() the port over STDOUT_FILENO and STDERR_FILENO,
     * which means the game inherited them and every LOG_* line - LOG_WARN
     * included - went to a port a machine without a physical UART does not
     * have. Writes to it fail, so the "no audio device" message the user
     * needs to see never reached the screen, while the game itself carried
     * on silently.
     *
     * Mirroring keeps the console and still gets the log onto the serial
     * line: a child of the init keeps re-reading the framebuffer console and
     * copying it to the port. Both destinations stay valid.
     */
    if (strstr(cmdline, "console=ttyS0") != NULL) {
        int ser = open("/dev/ttyS0", O_RDWR | O_NONBLOCK | O_NOCTTY);
        if (ser >= 0) {
            md_clone_to_serial(ser);
        }
    }

    say("minicraft iso: starting linux init");

    /*
     * Wait for /dev/fb0 (USB HID keyboards on real hardware can take a few
     * hundred milliseconds to enumerate).
     *
     * Input deliberately does NOT take part in this wait. A machine whose
     * keyboard is a USB one that has not registered yet, or a laptop whose
     * built-in keyboard reports no EV_KEY bitmap we can classify, would loop
     * here for the whole timeout and then carry on with an empty device list
     * - and with SDL built without libudev, an empty list means no keyboard
     * at all. Waiting longer only delays that; it does not fix it. So the
     * wait is for the framebuffer alone and the input list is retried below.
     */
    for (i = 0; i < 15; i++) {
        if (access("/dev/fb0", F_OK) == 0) {
            break;
        }
        usleep(100000);
    }

    if (access("/dev/fb0", F_OK) == 0) {
        say("  diag: /dev/fb0 present (framebuffer OK)");
    } else {
        say("  diag: WARNING - /dev/fb0 MISSING (video init will fail)");
    }
    if (access("/dev/dri/card0", F_OK) == 0) {
        say("  diag: /dev/dri/card0 present (DRM/KMS OK)");
    }
    if (access("/dev/snd/controlC0", F_OK) == 0) {
        say("  diag: /dev/snd/controlC0 present (ALSA audio OK)");
    } else {
        say("  diag: no ALSA sound card detected (running without audio)");
    }

    /*
     * Scan the input devices, retrying for a few seconds.
     *
     * This is the step that decides whether the game has a keyboard at all:
     * SDL2 here is built without libudev, so SDL_evdev.c's "no udev" branch
     * reads SDL_EVDEV_DEVICES and its documented fallback is a TODO. If no
     * valid list is exported, SDL starts with zero input devices - no keys,
     * no mouse - which is a title menu that never reacts.
     *
     * A single scan is not enough on real hardware. USB keyboards register
     * their event node well after the framebuffer appears, and hotplug is
     * not followed here (nothing is listening on the netlink socket), so the
     * one shot at t=0 is all there is. That is why QEMU, whose PS/2 keyboard
     * exists before init runs, always worked while a real machine with a USB
     * keyboard came up with an empty list.
     */
    evdevs = NULL;
    for (i = 0; i < 30; i++) {
        evdevs = scan_input_devices(i == 0);
        if (evdevs) {
            break;
        }
        usleep(100000);
    }

    if (evdevs) {
        snprintf(devdevs_env, sizeof devdevs_env,
                 "SDL_EVDEV_DEVICES=%s", evdevs);
        say(devdevs_env);
    } else {
        /*
         * Nothing we could classify. Export the conventional nodes anyway:
         * SDL opens each entry and simply skips the ones that are not there,
         * so naming event0..event31 costs nothing and rescues the case where
         * the nodes exist but their EVIOCGBIT query failed (permissions,
         * an unusual driver, a device that answered too slowly). Better than
         * handing SDL an unset variable, which it treats as "no devices".
         */
        size_t off = 0;
        int n;

        for (n = 0; n < 32 && off < sizeof devdevs_env - 40; n++) {
            off += (size_t) snprintf(devdevs_env + off, sizeof devdevs_env - off,
                                     "%s%x:/dev/input/event%d",
                                     n ? "," : "", MC_UDEV_KEYBOARD, n);
        }
        snprintf(devdevs_env + off, sizeof devdevs_env - off, ",%x:/dev/input/mice",
                 MC_UDEV_MOUSE);
        say("warn: no classifiable event device; falling back to event0..event31");
        say(devdevs_env);
    }

    if (cmdline_opt(cmdline, "simplefb_rot", rot_val, sizeof rot_val)) {
        snprintf(rot_env, sizeof rot_env, "SIMPLEFB_ROTATION=%c", rot_val[0]);
        say(rot_env);
    }
    cmdline_opt(cmdline, "minicraft_arch", arch_override, sizeof arch_override);

    game_bin = pick_minicraft_bin(arch_override,
                                  detected_arch, sizeof detected_arch);
    {
        char msg[256];
        snprintf(msg, sizeof msg, "  arch: kernel=%s -> exec %s",
                 detected_arch, game_bin);
        say(msg);
    }

    {
        const char *envp[16];
        int nenv = 0;
        const char *game_argv[] = { "minicraft", NULL };

        envp[nenv++] = "HOME=/";
        envp[nenv++] = "USER=root";
        envp[nenv++] = "TERM=linux";
        envp[nenv++] = "PATH=/usr/sbin:/usr/bin:/sbin:/bin";
        envp[nenv++] = "SDL_VIDEODRIVER=KMSDRM";
        envp[nenv++] = "SDL_AUDIODRIVER=alsa";
        if (access("/usr/share/alsa/alsa.conf", R_OK) == 0) {
            envp[nenv++] = "ALSA_CONFIG_PATH=/usr/share/alsa/alsa.conf";
        }
        if (devdevs_env[0]) {
            envp[nenv++] = devdevs_env;
        }
        if (rot_env[0]) {
            envp[nenv++] = rot_env;
        }
        envp[nenv] = NULL;

        /* Fork so PID 1 stays alive to reap the game and power off cleanly
         * instead of triggering a kernel panic on exit. */
        pid_t pid = fork();
        if (pid < 0) {
            /* Fallback: exec directly if fork failed. */
            execve(game_bin, (char *const *) game_argv, (char *const *) envp);
        } else if (pid == 0) {
            execve(game_bin, (char *const *) game_argv, (char *const *) envp);
            {
                char msg[200];
                int len = snprintf(msg, sizeof msg,
                                   "error: exec %s failed: %s\n",
                                   game_bin, strerror(errno));
                if (len > 0) {
                    xwrite(STDERR_FILENO, msg, (size_t) len);
                }
            }
            _exit(127);
        } else {
            int status = 0;
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
            {
                char msg[128];
                if (WIFEXITED(status)) {
                    snprintf(msg, sizeof msg,
                             "minicraft iso: game exited (code %d)",
                             WEXITSTATUS(status));
                } else if (WIFSIGNALED(status)) {
                    snprintf(msg, sizeof msg,
                             "minicraft iso: game terminated (signal %d)",
                             WTERMSIG(status));
                } else {
                    snprintf(msg, sizeof msg, "minicraft iso: game ended");
                }
                say(msg);
            }
        }
    }

    poweroff_forever();
    return 1;
}
