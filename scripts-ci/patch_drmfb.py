import sys, re
common, comp = sys.argv[1], sys.argv[2]
for f in ("drivers/gpu/drm/drm_framebuffer.c",
          "drivers/gpu/drm/drm_gem_framebuffer_helper.c"):
    p = common + "/" + f
    s = open(p).read()
    # after the last #include, redirect DRM_DEBUG_KMS to pr_info
    last = [m.end() for m in re.finditer(r'^#include .*\n', s, re.M)][-1]
    hook = ('\n#undef DRM_DEBUG_KMS\n'
            '#define DRM_DEBUG_KMS(fmt, ...) pr_info("X669KMS %s: " fmt, __func__, ##__VA_ARGS__)\n'
            '#undef drm_dbg_kms\n'
            '#define drm_dbg_kms(drm, fmt, ...) pr_info("X669KMS %s: " fmt, __func__, ##__VA_ARGS__)\n')
    s = s[:last] + hook + s[last:]
    open(p, "w").write(s)
p = comp + "/bsp/modules/kernel5.15/display/dispc/sprd_drm.c"
s = open(p).read()
old = "drm->mode_config.allow_fb_modifiers = false;"
assert s.count(old) == 1
open(p, "w").write(s.replace(old, "drm->mode_config.allow_fb_modifiers = true;"))
print("drmfb ok")
