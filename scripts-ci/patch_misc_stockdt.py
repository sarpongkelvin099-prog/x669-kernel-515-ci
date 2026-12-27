#!/usr/bin/env python3
"""v7: make 5.15 drivers accept the stock (5.4-era) X669 device tree, plus a timer race fix.
usage: patch_misc_stockdt.py <kernel_src_dir>"""
import sys, os
root = sys.argv[1]

def sub(path, old, new):
    p = os.path.join(root, path)
    s = open(p).read()
    assert s.count(old) == 1, (path, s.count(old))
    open(p, 'w').write(s.replace(old, new))

# ADI bus: stock DT says sprd,qogirl6-adi (X6525 says ums9230-adi, ums512-adi)
sub('drivers/spi/spi-sprd-adi.c',
    '\t{\n\t\t.compatible = "sprd,ums512-adi",\n\t\t.data = &ums512_data,\n\t},\n',
    '\t{\n\t\t.compatible = "sprd,ums512-adi",\n\t\t.data = &ums512_data,\n\t},\n'
    '\t{\n\t\t.compatible = "sprd,qogirl6-adi",\n\t\t.data = &ums512_data,\n\t},\n')
# PWM (backlight later)
sub('drivers/pwm/pwm-sprd.c',
    '\t{ .compatible = "sprd,ums512-pwm", \t.data = (void *)&sharkl5pro_data},\n',
    '\t{ .compatible = "sprd,ums512-pwm", \t.data = (void *)&sharkl5pro_data},\n'
    '\t{ .compatible = "sprd,qogirl6-pwm", \t.data = (void *)&sharkl5pro_data},\n')
# timer IRQ can fire before the clockevent handler is installed -> NULL call (pc : 0x0)
sub('drivers/clocksource/timer-sprd.c',
    '\tce->event_handler(ce);\n\treturn IRQ_HANDLED;',
    '\tif (ce->event_handler)\n\t\tce->event_handler(ce);\n\treturn IRQ_HANDLED;')

# soc-id: stock DT uses chip_id/plat_id/... (underscore); 5.15 driver wants chip-id/plat-id/... (hyphen).
# Without it the UFS driver logs "fail to get soc id -22" and repeatedly re-inits the link.
sub('drivers/misc/sprd_soc_id.c',
    '\tuint32_t args[2];\n\n\tfor (i = 0; i < ARRAY_SIZE(syscon_name); i++) {\n\t\tpname = syscon_name[i];\n\t\ttregmap =  syscon_regmap_lookup_by_phandle_args(np, pname, 2, args);\n',
    '\tuint32_t args[2];\n\tchar alt[24];\n\tint k;\n\n\tfor (i = 0; i < ARRAY_SIZE(syscon_name); i++) {\n\t\tpname = syscon_name[i];\n\t\ttregmap =  syscon_regmap_lookup_by_phandle_args(np, pname, 2, args);\n'
    '\t\tif (IS_ERR_OR_NULL(tregmap)) {\n\t\t\tstrscpy(alt, pname, sizeof(alt));\n\t\t\tfor (k = 0; alt[k]; k++)\n\t\t\t\tif (alt[k] == \'-\')\n\t\t\t\t\talt[k] = \'_\';\n'
    '\t\t\ttregmap = syscon_regmap_lookup_by_phandle_args(np, alt, 2, args);\n\t\t}\n')
print('patch_misc_stockdt: ok')


# --- v14 test only: SELinux permissive-forever (stock 5.4 vendor sepolicy lacks dma-heap rules) ---
import re as _re
_f = sys.argv[1] + "/security/selinux/include/security.h"
_t = open(_f).read()
_t2, _n = _re.subn(r"(static inline bool enforcing_enabled\(struct selinux_state \*state\)\s*\{\s*)return [^;]+;",
                   r"\1return false; /* X669 bring-up: permissive */", _t)
assert _n == 2, _n
open(_f, "w").write(_t2)
print("selinux forced permissive")


# --- v23: report SIGABRT origin of graphics processes ---
_f = sys.argv[1] + "/kernel/signal.c"
_t = open(_f).read()
_a = "\tspin_unlock_irq(&sighand->siglock);\nout:\n\tksig->sig = signr;\n"
_b = "\tfatal:\n\t\tspin_unlock_irq(&sighand->siglock);\n"
assert _t.count(_a) == 1 and _t.count(_b) == 1
_t = _t.replace(_a, "\tspin_unlock_irq(&sighand->siglock);\nout:\n\tif (signr == SIGABRT || signr == SIGSEGV || signr == SIGBUS || signr == SIGILL || signr == SIGFPE || signr == SIGSYS)\n\t\tx669_abort_report(signr);\n\tksig->sig = signr;\n")
_t = _t.replace(_b, "\tfatal:\n\t\tspin_unlock_irq(&sighand->siglock);\n\t\tif (signr == SIGABRT || signr == SIGSEGV || signr == SIGBUS || signr == SIGILL || signr == SIGFPE || signr == SIGSYS)\n\t\t\tx669_abort_report(signr);\n")
_t = _t.replace("bool get_signal(struct ksignal *ksig)", "extern void x669_abort_report(int sig);\nbool get_signal(struct ksignal *ksig)", 1)
assert "extern void x669_abort_report" in _t
open(_f, "w").write(_t)
print("abort reporter hooked")
