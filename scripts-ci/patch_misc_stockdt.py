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
print('patch_misc_stockdt: ok')
