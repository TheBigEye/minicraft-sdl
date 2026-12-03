/*
 * init.c - the initramfs init for the Linux ISO boot option (phase 3).
 *
 * The kernel boots into this initramfs with the game as a statically linked
 * binary. This init does the minimal setup the game (SDL2 KMSDRM + ALSA)
 * needs and hands over to it:
 *
 *   * /dev present (devtmpfs) so the DRM/KMS framebuffer device and the ALSA
 *     nodes exist for the game to open;
 *   * a sane environment (HOME, TERM, PATH) plus the SDL driver hints as a
 *     belt-and-braces override (the binary is also built with USE_FB, so it
 *     forces KMSDRM itself);
 *   * exec the game. There is no "return to init": if the game exits, we
 *     report it and power off.
 *
 * Built with -static so the initramfs is just this binary plus the game -
 * no shared libraries to carry. MINICRAFT_BIN is set at build time.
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
#include <linux/reboot.h>
#include <linux/input.h>

#ifndef MINICRAFT_BIN
#define MINICRAFT_BIN "/usr/bin/minicraft"
#endif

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

/* Make sure /dev is a populated devtmpfs.
 *
 * The initramfs root is NOT a block root, so the kernel skips
 * prepare_namespace() (it only runs when there is no /init) and therefore
 * never mounts devtmpfs for us. We must do it here. The mount needs a /dev
 * directory to exist as the mount point; the initramfs ships one, but create
 * it defensively in case it is missing. Ignore EBUSY (already mounted) and
 * EEXIST from mkdir (it is there). */
static void ensure_dev(void) {
    if (access("/dev/null", F_OK) == 0) {
        return;   /* already there */
    }
    mkdir("/dev", 0755);
    if (mount("devtmpfs", "/dev", "devtmpfs", 0, "mode=0755,size=8M") != 0
        && errno != EBUSY) {
        say("warn: could not mount devtmpfs on /dev");
    }
}

/* The ISO kernel and the static SDL2 are both built without libudev, so
 * SDL's evdev layer (src/core/linux/SDL_evdev.c) takes its "no udev" branch:
 * the ONLY way it learns about input devices is the SDL_EVDEV_DEVICES
 * environment variable, a comma-separated list of "class:path" pairs.
 * Without it the devices the kernel's atkbd/atmib drivers create under
 * /dev/input exist but SDL never opens them - the game would render but
 * have no keyboard or mouse at all.
 *
 * So scan /dev/input the caveman way (SDL's own TODO comment): for every
 * event node query the supported event types (EVIOCGBIT(EV)) and register
 * the device with the SDL_UDEV device class that matches it
 * (src/core/linux/SDL_evdev_capabilities.h):
 *     0x0001 = mouse    (relative axes, e.g. the PS/2 AUX port)
 *     0x0002 = keyboard (keys, e.g. the PS/2 KBD port)
 * Nodes with neither (or both, e.g. some tablets) get the OR of the bits.
 * Registering a keyboard-only EV_KEY node such as the ACPI power button is
 * harmless: SDL merely polls it for key events that never arrive.
 *
 * Returns a pointer to a static buffer "cls:path,cls:path,..." or NULL when
 * no usable device was found. */
#define MC_UDEV_MOUSE    0x0001
#define MC_UDEV_KEYBOARD 0x0002

static const char *scan_input_devices(void) {
    static char buf[4096];
    DIR *d;
    struct dirent *e;
    size_t off = 0;
    int nodes = 0;

    buf[0] = '\0';
    d = opendir("/dev/input");
    if (!d) {
        say("  (scan: /dev/input missing)");
        return NULL;
    }
    while ((e = readdir(d)) != 0) {
        char path[280];   /* "/dev/input/" + up to NAME_MAX(255) + NUL */
        unsigned long evbit[((EV_MAX + 63) / 64)];
        int fd;
        int cls = 0;

        if (strncmp(e->d_name, "event", 5) != 0) {
            continue;
        }
        if (strlen(e->d_name) > 200) {
            continue;     /* not a real event node name; skip defensively */
        }
        nodes++;
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) {
            continue;
        }
        /* EVIOCGBIT(0, ...) returns the bitmap of supported event types
         * (EV_KEY, EV_REL, ...); the other values of the first argument ask
         * for per-type code bitmaps and are not what we want here. */
        memset(evbit, 0, sizeof evbit);
        if (ioctl(fd, EVIOCGBIT(0, sizeof evbit), evbit) >= 0) {
            if ((evbit[EV_KEY / 64] >> (EV_KEY % 64)) & 1) {
                cls |= MC_UDEV_KEYBOARD;
            }
            if ((evbit[EV_REL / 64] >> (EV_REL % 64)) & 1) {
                cls |= MC_UDEV_MOUSE;
            }
        }
        close(fd);
        {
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
        char dbg[96];
        snprintf(dbg, sizeof dbg,
                 "  (scan: no usable device among %d event node(s))", nodes);
        say(dbg);
        return NULL;
    }
    buf[off - 1] = '\0';   /* drop the trailing comma */
    return buf;
}

int main(int argc, char **argv) {
    (void) argc;
    (void) argv;

    /* Populate /dev (devtmpfs) FIRST: the initramfs rootfs is not the block
     * root, so the kernel never mounts devtmpfs for us (prepare_namespace()
     * is skipped when /init exists), and /dev/console does not exist until we
     * mount it. Without this there is no /dev/fb0, no /dev/input and no
     * console for the game. */
    ensure_dev();

    /* Become session leader and make /dev/console our controlling terminal,
     * so the game's stdout/stderr (and its own console use) have a home. */
    if (setsid() == 0) {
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

    say("minicraft iso: linux boot option - starting game");
    say("  video: SDL2 KMSDRM on the EFI framebuffer (simpledrm)");
    say("  audio: ALSA (HDA) if a device is present");

    /* No libudev anywhere in this image: advertise the evdev devices to SDL
     * explicitly, or its input layer would never open them. */
    const char *evdevs = scan_input_devices();
    char devdevs_env[4480];
    if (evdevs) {
        snprintf(devdevs_env, sizeof devdevs_env,
                 "SDL_EVDEV_DEVICES=%s", evdevs);
        say(devdevs_env);
    } else {
        say("warn: no /dev/input event devices found; the game will have no input");
    }

    const char *envp[] = {
        "HOME=/",
        "USER=root",
        "TERM=linux",
        "PATH=/usr/sbin:/usr/bin:/sbin:/bin",
        "SDL_VIDEODRIVER=KMSDRM",
        "SDL_AUDIODRIVER=alsa",
        evdevs ? devdevs_env : (const char *) 0,
        0
    };

    say("execing " MINICRAFT_BIN);
    execle(MINICRAFT_BIN, "minicraft", (char *) 0, envp);

    /* Only reached if exec failed. */
    {
        char msg[200];
        int len = snprintf(msg, sizeof msg,
                           "error: exec " MINICRAFT_BIN " failed: %s\n",
                           strerror(errno));
        if (len > 0) {
            xwrite(STDERR_FILENO, msg, (size_t) len);
        }
    }
    say("halting");
    sync();
    reboot(LINUX_REBOOT_CMD_POWER_OFF);
    for (;;) {
        pause();
    }
    return 1;
}
