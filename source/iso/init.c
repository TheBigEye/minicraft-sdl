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
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <linux/reboot.h>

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

/* Make sure /dev is a populated devtmpfs; ignore EBUSY (the kernel already
 * mounted it when CONFIG_DEVTMPFS_MOUNT is set). */
static void ensure_dev(void) {
    if (access("/dev/null", F_OK) == 0) {
        return;   /* already there */
    }
    if (mount("devtmpfs", "/dev", "devtmpfs", 0, "mode=0755,size=1M") != 0
        && errno != EBUSY) {
        say("warn: could not mount devtmpfs on /dev");
    }
}

int main(int argc, char **argv) {
    (void) argc;
    (void) argv;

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

    ensure_dev();

    say("minicraft iso: linux boot option - starting game");
    say("  video: SDL2 KMSDRM on the EFI framebuffer (simpledrm)");
    say("  audio: ALSA (HDA) if a device is present");

    const char *envp[] = {
        "HOME=/",
        "USER=root",
        "TERM=linux",
        "PATH=/usr/sbin:/usr/bin:/sbin:/bin",
        "SDL_VIDEODRIVER=KMSDRM",
        "SDL_AUDIODRIVER=alsa",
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
