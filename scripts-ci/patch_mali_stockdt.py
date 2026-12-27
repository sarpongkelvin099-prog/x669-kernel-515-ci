#!/usr/bin/env python3
"""Make Mali natt platform glue tolerate a stock (5.4-era) GPU DT node that lacks
top_dvfs_cfg / gpu_top_state etc. syscon-args properties (lookup returns ERR_PTR)."""
import sys, glob, re
root = sys.argv[1]
n = 0
for f in glob.glob(root + "/bsp/modules/kernel5.15/gpu/sprd/natt/platform/*/mali_kbase_config_*.c"):
    s = open(f).read()
    if "regmap_ptr" not in s or "x_rub_fn" in s:
        continue
    helper = '''
static inline int x_rub_fn(struct regmap *m, unsigned int r, unsigned int mk, unsigned int v)
{ if (IS_ERR_OR_NULL(m)) return -ENODEV; return regmap_update_bits(m, r, mk, v); }
static inline int x_rd_fn(struct regmap *m, unsigned int r, unsigned int *v)
{ if (IS_ERR_OR_NULL(m)) { *v = 0; return -ENODEV; } return regmap_read(m, r, v); }
#define regmap_update_bits(m, r, mk, v) x_rub_fn((m), (r), (mk), (v))
#define regmap_read(m, r, v) x_rd_fn((m), (r), (v))
'''
    s = s.replace('#include <linux/regmap.h>\n', '#include <linux/regmap.h>\n#include <linux/err.h>\n' + helper, 1)
    assert helper in s, f
    open(f, 'w').write(s)
    n += 1
    print("patched", f)
assert n, "no mali platform file patched"


# --- v26: log failing kbase ioctls (x669_klog lives in the kernel) ---
for f in glob.glob(root + "/bsp/modules/kernel5.15/gpu/natt/mali/mali_kbase_core_linux.c"):
    s = open(f).read()
    if "kbase_ioctl_inner" in s:
        continue
    a = "static long kbase_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)\n{"
    assert s.count(a) == 1
    s = s.replace(a, "static long kbase_ioctl_inner(struct file *filp, unsigned int cmd, unsigned long arg)\n{")
    b = "static const struct file_operations kbase_fops"
    assert s.count(b) == 1
    wrapper = '''extern void x669_klog(const char *fmt, ...);
static long kbase_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	static atomic_t x_n = ATOMIC_INIT(0);
	long r = kbase_ioctl_inner(filp, cmd, arg);

	if (r < 0 && atomic_inc_return(&x_n) < 400)
		x669_klog("X669KB: ioctl type=%c nr=%u size=%u ret=%ld comm=%s\\n",
			  _IOC_TYPE(cmd), _IOC_NR(cmd), _IOC_SIZE(cmd), r, current->comm);
	return r;
}

'''
    s = s.replace(b, wrapper + b, 1)
    open(f, "w").write(s)
    print("patched ioctl logging", f)
