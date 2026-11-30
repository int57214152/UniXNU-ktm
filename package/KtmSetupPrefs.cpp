// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// Write the setup-done preferences into the mounted RAM Data volume before
// launchd runs. This skips the Setup Assistant "press Home" gate and keeps the
// display awake without an input driver. Blob content is generated offline by
// scripts/build_ktm_setup_prefs.py from the ios-sweet preference set.

#include <sys/errno.h>
#include <sys/fcntl.h>
#include <sys/vnode.h>
#include <sys/vnode_internal.h>
#include <sys/vfs_context.h>

#include "KtmSetupPrefs.generated.h"

extern "C" int ktm_setup_prefs_written;

static int
ktm_write_one_pref(vfs_context_t ctx, const struct KtmSetupPref *pref)
{
    vnode_t vp = NULLVP;
    int error = vnode_open(pref->path, O_CREAT | O_TRUNC | FWRITE | O_NOFOLLOW, 0644, 0, &vp, ctx);
    if (error) {
        return error;
    }
    int resid = 0;
    error = vn_rdwr(UIO_WRITE, vp, (caddr_t)(uintptr_t)pref->data, (int)pref->length, 0,
                    UIO_SYSSPACE, IO_NOAUTH | IO_UNIT, vfs_context_ucred(ctx), &resid,
                    vfs_context_proc(ctx));
    if (!error && resid) {
        error = EIO;
    }
    if (!error) {
        struct vnode_attr va;
        VATTR_INIT(&va);
        VATTR_SET(&va, va_uid, 501);
        VATTR_SET(&va, va_gid, 501);
        VATTR_SET(&va, va_mode, 0644);
        error = vnode_setattr(vp, &va, ctx);
    }
    int close_error = vnode_close(vp, FWRITE, ctx);
    if (!error) {
        error = close_error;
    }
    return error;
}

extern "C" int
ktm_write_setup_prefs(void)
{
    vfs_context_t ctx = vfs_context_current();
    if (!ctx) {
        return EINVAL;
    }
    for (unsigned index = 0; index < ktm_setup_pref_count; index++) {
        if (ktm_write_one_pref(ctx, &ktm_setup_prefs[index])) {
            return EIO + (int)index;
        }
        __atomic_add_fetch(&ktm_setup_prefs_written, 1, __ATOMIC_RELEASE);
    }
    return 0;
}

extern "C" int ktm_setup_prefs_written = 0;
