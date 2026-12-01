/*
 * uefi_main.c - The UEFI application entry point.
 *
 * A UEFI app is a PE/COFF image whose entry (efi_main) the firmware calls
 * with the image handle and the system table. Here that means: wire the
 * shim's hooks to the protocols the firmware actually has, run the game's
 * own main(), and return - returning from the entry is how a UEFI
 * application exits (there is no OS to return to; the firmware tears the
 * image down, which also frees its pool memory).
 *
 * Escape closes the game: there is no window manager, and an app booted as
 * BOOTX64.EFI has nothing else to give control back to.
 */
#include <stdint.h>
#include <stddef.h>

#include "uefi.h"
#include "shim/stdio.h"

/* installed by this file, used by crt.c / sdl_shim.c. */
void uefi_crt_init(void *(*alloc)(size_t), void (*free_fn)(void *),
                   void (*out)(const char *),
                   void (*clock)(unsigned long long *sec, unsigned int *usec));
void uefi_shim_install(EFI_SYSTEM_TABLE *st,
                       EFI_SIMPLE_TEXT_INPUT_PROTOCOL *sti,
                       EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *err,
                       EFI_GRAPHICS_OUTPUT_PROTOCOL *gop);
unsigned long long uefi_shim_now_us(void);
extern int main(int argc, char **argv);

static EFI_SYSTEM_TABLE *s_st;

/* --- memory ---------------------------------------------------------------- */

static void *pool_alloc(size_t size) {
    VOID *mem = 0;

    if (s_st->BootServices->AllocatePool(EFI_LOADER_DATA, (UINTN) size, &mem)
        != EFI_SUCCESS) {
        return 0;
    }
    return mem;
}

static void pool_free(void *mem) {
    if (mem != 0) {
        s_st->BootServices->FreePool(mem);
    }
}

/* --- console ---------------------------------------------------------------- */

static EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *console(void) {
    if (s_st->StdErr != 0) {
        return s_st->StdErr;
    }
    return s_st->ConOut;
}

static void console_out(const char *text) {
    CHAR16 line[512];
    size_t n;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *out = console();

    if (out == 0) {
        return;
    }
    for (n = 0; text[n] != 0 && n + 2 < sizeof line / 2; n++) {
        line[n] = (CHAR16) (unsigned char) text[n];
    }
    line[n] = 0;
    out->OutputString(out, line);
}

/* --- clock ------------------------------------------------------------------- */

/* Days since 1970-01-01 for a proleptic Gregorian date (UEFI dates are
 * Gregorian); the same algorithm the kernel uses for mktime, run forward. */
static unsigned long long days_from_civil(unsigned int y, unsigned int m,
                                          unsigned int d) {
    y -= m <= 2;
    unsigned long long era = (y >= 0 ? y : y - 399) / 400;
    unsigned int yoe = (unsigned int) (y - era * 400);
    unsigned int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

    return era * 146097ULL + doe - 719468ULL;
}

static void efi_clock(unsigned long long *sec, unsigned int *usec) {
    EFI_TIME t;

    if (s_st->RuntimeServices == 0) {
        *sec = 0;
        *usec = 0;
        return;
    }
    if (((EFI_RUNTIME_SERVICES *) s_st->RuntimeServices)->GetTime(&t, 0)
        != EFI_SUCCESS) {
        *sec = 0;
        *usec = 0;
        return;
    }
    *sec = days_from_civil(t.Year, t.Month, t.Day);
    *usec = (unsigned int) (t.Nanosecond / 1000);
}

/* the shim's time source (shared with its key-hold accounting). */
unsigned long long uefi_shim_now_us(void) {
    unsigned long long sec;
    unsigned int usec;

    efi_clock(&sec, &usec);
    return sec * 1000000ULL + usec;
}

/* --- entry ---------------------------------------------------------------------- */

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image_handle, EFI_SYSTEM_TABLE *system_table) {
    char *argv[1];

    (void) image_handle;
    s_st = system_table;

    if (system_table == 0) {
        return EFI_INVALID_PARAMETER;
    }
    if (system_table->Hdr.Revision < MINICRAFT_MIN_UEFI_REVISION) {
        /* The table layouts decoded in uefi.h are verified identical across
         * UEFI 2.9 and 2.10 (EDK2 edk2-stable202102 vs master). Anything
         * older than 2.9 might have shifted offsets, so it is rejected. */
        return EFI_INCOMPATIBLE_VERSION;
    }

    uefi_crt_init(pool_alloc, pool_free, console_out, efi_clock);
    shim_stdio_init();
    uefi_shim_install(system_table,
                      (VOID *) system_table->ConIn,
                      (VOID *) console(),
                      0);   /* the shim locates the GOP itself. */

    argv[0] = "minicraft";
    main(1, argv);
    return EFI_SUCCESS;
}
