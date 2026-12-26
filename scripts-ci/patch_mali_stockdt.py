#!/usr/bin/env python3
"""Make Mali natt platform glue tolerate a stock (5.4-era) GPU DT node that lacks
top_dvfs_cfg / gpu_top_state etc. syscon-args properties (lookup returns ERR_PTR)."""
import sys, glob, re
root = sys.argv[1]
n = 0
for f in glob.glob(root + "/bsp/modules/kernel5.15/gpu/sprd/natt/platform/*/mali_kbase_config_*.c"):
    s = open(f).read()
    if "regmap_ptr" not in s or "x_rub" in s:
        continue
    helper = '''
#define x_rub(m, ...) do { if (!IS_ERR_OR_NULL(m)) regmap_update_bits((m), __VA_ARGS__); } while (0)
static inline int x_rd(struct regmap *m, unsigned int reg, unsigned int *v)
{ if (IS_ERR_OR_NULL(m)) { *v = 0; return -ENODEV; } return regmap_read(m, reg, v); }
'''
    s = re.sub(r'\bregmap_update_bits\(', 'x_rub(', s)
    s = re.sub(r'\bregmap_read\(', 'x_rd(', s)
    # insert helpers after the regmap include
    s = s.replace('#include <linux/regmap.h>\n', '#include <linux/regmap.h>\n#include <linux/err.h>\n' + helper, 1)
    assert 'x_rub' in s and helper in s, f
    open(f, 'w').write(s)
    n += 1
    print("patched", f)
assert n, "no mali platform file patched"
