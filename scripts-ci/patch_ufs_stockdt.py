#!/usr/bin/env python3
"""Make the 5.15 Unisoc UFS driver (ums9230 / qogirl6) bind to the STOCK 5.4-era X669 device tree:
 - accept compatible "sprd,ufshc"
 - reset controls optional -> fall back to the syscon reset bits (ap_apb_ufs_rst / ap_apb_ufs_glb_rst)
 - vdd-* regulators optional
 - ap_apb_cfg_frc_on syscon optional
usage: patch_ufs_stockdt.py <kernel tree>"""
import re, sys
root = sys.argv[1]
d = root + '/drivers/scsi/ufs/'

def rw(path, fn):
    t = open(path).read()
    t2 = fn(t)
    assert t2 != t, path
    open(path, 'w').write(t2)

# 1. compatible
rw(d + 'ufs-sprd.c', lambda t: t.replace(
    '{ .compatible = "sprd,ufshc-ums9230", .data = &ufs_hba_sprd_ums9230_vops },',
    '{ .compatible = "sprd,ufshc-ums9230", .data = &ufs_hba_sprd_ums9230_vops },\n'
    '\t{ .compatible = "sprd,ufshc", .data = &ufs_hba_sprd_ums9230_vops },', 1))

# 2. struct
rw(d + 'ufs-sprd-qogirl6.h', lambda t: t.replace(
    '\tstruct reset_control *ap_apb_ufs_rst;',
    '\tstruct syscon_ufs x_rst_sc;\n\tstruct syscon_ufs x_glb_rst_sc;\n\tstruct reset_control *ap_apb_ufs_rst;', 1))

def q(t):
    # helper before parse_dt
    helper = '''static int x_rst(struct reset_control *rc, struct syscon_ufs *sc, bool assert)
{
	if (rc)
		return assert ? reset_control_assert(rc) : reset_control_deassert(rc);
	if (!sc->regmap)
		return -ENODEV;
	return regmap_update_bits(sc->regmap, sc->reg, sc->mask, assert ? sc->mask : 0);
}

'''
    k = 'static int ufs_sprd_priv_parse_dt('
    assert k in t
    t = t.replace(k, helper + k, 1)
    # resets optional
    t = re.sub(r'\tpriv->ap_apb_ufs_rst = devm_reset_control_get\(dev, "ufs_rst"\);\n\tif \(IS_ERR\(priv->ap_apb_ufs_rst\)\) \{.*?\n\t\}\n',
               '\tpriv->ap_apb_ufs_rst = devm_reset_control_get_optional(dev, "ufs_rst");\n'
               '\tif (IS_ERR(priv->ap_apb_ufs_rst))\n\t\tpriv->ap_apb_ufs_rst = NULL;\n'
               '\tufs_sprd_get_syscon_reg(dev->of_node, &priv->x_rst_sc, "ap_apb_ufs_rst");\n', t, 1, re.S)
    t = re.sub(r'\tpriv->ap_apb_ufs_glb_rst = devm_reset_control_get\(dev, "ufs_glb_rst"\);\n\tif \(IS_ERR\(priv->ap_apb_ufs_glb_rst\)\) \{.*?\n\t\}\n',
               '\tpriv->ap_apb_ufs_glb_rst = devm_reset_control_get_optional(dev, "ufs_glb_rst");\n'
               '\tif (IS_ERR(priv->ap_apb_ufs_glb_rst))\n\t\tpriv->ap_apb_ufs_glb_rst = NULL;\n'
               '\tufs_sprd_get_syscon_reg(dev->of_node, &priv->x_glb_rst_sc, "ap_apb_ufs_glb_rst");\n', t, 1, re.S)
    t = t.replace('reset_control_assert(priv->ap_apb_ufs_glb_rst)', 'x_rst(priv->ap_apb_ufs_glb_rst, &priv->x_glb_rst_sc, true)')
    t = t.replace('reset_control_deassert(priv->ap_apb_ufs_glb_rst)', 'x_rst(priv->ap_apb_ufs_glb_rst, &priv->x_glb_rst_sc, false)')
    t = t.replace('reset_control_assert(priv->ap_apb_ufs_rst)', 'x_rst(priv->ap_apb_ufs_rst, &priv->x_rst_sc, true)')
    t = t.replace('reset_control_deassert(priv->ap_apb_ufs_rst)', 'x_rst(priv->ap_apb_ufs_rst, &priv->x_rst_sc, false)')
    # regulators optional (stock DT has none): keep going, NULL-guard the voltage reads
    for n in ('vddgen0', 'avdd12', 'avdd18', 'vddcore', 'vddmodem'):
        t = re.sub(r'(\tpriv->%s = devm_regulator_get\(dev, "vdd-%s"\);\n)\tif \(IS_ERR\(priv->%s\)\) \{.*?\n\t\}\n' % (n, n, n),
                   r'\1\tif (IS_ERR(priv->%s))\n\t\tpriv->%s = NULL;\n' % (n, n), t, 1, re.S)
        t = t.replace('regulator_get_voltage(priv->%s)' % n, '(priv->%s ? regulator_get_voltage(priv->%s) : 0)' % (n, n))
    # cfg_frc_on optional
    t = t.replace('\t\tregmap_update_bits(priv->ap_apb_cfg_frc_on.regmap,',
                  '\t\tif (priv->ap_apb_cfg_frc_on.regmap)\n\t\tregmap_update_bits(priv->ap_apb_cfg_frc_on.regmap,')
    return t
rw(d + 'ufs-sprd-qogirl6.c', q)
print('ufs stock-dt patch applied')

# 5.15 hibern8 exit fails every few seconds on this board ("pwr ctrl cmd 0x18 failed upmcrs:0x2" ->
# hw reset, ~70 resets in 5 min; stock 5.4 has none): keep the link active (no h8 on clock gating,
# no runtime suspend) so system_server isn't stalled by repeated UFS resets.
def nohb(t):
    a = '\thba->caps |= UFSHCD_CAP_CLK_GATING | UFSHCD_CAP_CRYPTO |\n\t\t     UFSHCD_CAP_WB_EN | UFSHCD_CAP_HIBERN8_WITH_CLK_GATING;\n'
    assert a in t
    t = t.replace(a, '\thba->caps |= UFSHCD_CAP_CRYPTO | UFSHCD_CAP_WB_EN;\n\tpm_runtime_forbid(hba->dev);\n', 1)
    if '#include <linux/pm_runtime.h>' not in t:
        t = t.replace('#include <linux/', '#include <linux/pm_runtime.h>\n#include <linux/', 1)
    return t
rw(d + 'ufs-sprd-qogirl6.c', nohb)
print('ufs: hibern8/clock-gating/runtime-pm disabled')
