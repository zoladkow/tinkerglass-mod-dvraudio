/*
 * What differs between the goggles models and tinkerglass versions: the only file that knows.
 *
 * NEEDS TINKERGLASS #238 (Goggles N3 support), marked below:
 * - tg_sym.h, which finds DJI's functions in libraries the N3's UI loads privately (RTLD_LOCAL). Without it (tinkerglass
 *   main, Goggles 3) dlsym finds them, as DJI's libraries are global there.
 * - the flat install, where programs are /vendor/tg_<mod>_<program> files next to the preload instead of
 *   <files>/bin/<program>: dji_services may not run programs from /data on the N3.
 * - tg_ui_color, the colors of the theme in effect, for a program that draws (SDK 1.6). Without it: tinkerglass's
 *   own colors.
 *
 * Included by the preload (ui/) and the program (rec/).
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef DVRAUDIO_PLATFORM_H
#define DVRAUDIO_PLATFORM_H
#include <dlfcn.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "tg.h"
#include "tg_contract.h"

#if __has_include("tg_sym.h")                      /* tinkerglass #238 (Goggles N3) */
#include "tg_sym.h"
#else
static inline void *tg_sym(const char *name) { return dlsym(RTLD_DEFAULT, name); }
#endif

typedef struct { const void *addr; char path[512]; } pf_self;

static inline int pf_self_cb(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    pf_self *s = data;
    for (unsigned i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *p = &info->dlpi_phdr[i];
        const uintptr_t at = (uintptr_t)info->dlpi_addr + p->p_vaddr;
        if (p->p_type == PT_LOAD && (uintptr_t)s->addr >= at && (uintptr_t)s->addr < at + p->p_memsz) {
            snprintf(s->path, sizeof s->path, "%s", info->dlpi_name ? info->dlpi_name : "");
            return 1;
        }
    }
    return 0;
}

/*
 * One of this mod's programs: 0 with its path, or -1. `files`: the mod's installed files (TG_PATH_KIND_FILES).
 * Goggles 3: <files>/bin/<name>. Goggles N3 (#238): the file next to this preload, /vendor/tg_<id>.so, named
 * /vendor/tg_<id>_<name> (host/core/src/flat.ts, flatBinName).
 */
static inline int pf_program(const char *files, const char *id, const char *name, char *out, size_t n) {
    if (files && *files && (size_t)snprintf(out, n, "%s/bin/%s", files, name) < n && access(out, X_OK) == 0) return 0;
    pf_self s = { (const void *)pf_program, "" };
    dl_iterate_phdr(pf_self_cb, &s);
    const char *slash = strrchr(s.path, '/');
    if (slash && (size_t)snprintf(out, n, "%.*s/tg_%s_%s", (int)(slash - s.path), s.path, id, name) < n &&
        access(out, X_OK) == 0) return 0;
    return -1;
}

/* tg_ui.h is included first by a program that draws */
#if defined(TG_UI_H_INCLUDED) && TG_SDK_MAJOR == 1 && TG_SDK_MINOR < 6      /* SDK 1.6: tinkerglass #238 */
static inline uint32_t tg_ui_color(const tg_ui *ui, int role) {
    static const uint32_t ORIGINAL[TG_PAL_COUNT] = {      /* device/lib/ui/draw.c, tinkerglass main */
        0xff050a0bu, 0x30ffffffu, 0xffe8f1f1u, 0xffa3b5b7u, 0xff5fd4c4u, 0xff062320u, 0xff5ab4f0u, 0xff3a4b4eu,
        0xff0b1315u, 0xff1e3f3du, 0xff091113u, 0xff101d20u, 0xff122226u, 0xff1a2f33u, 0xff1c2d30u, 0xff123a35u,
    };
    (void)ui;
    return role >= 0 && role < TG_PAL_COUNT ? ORIGINAL[role] : 0xffffffffu;
}
#endif

#endif
