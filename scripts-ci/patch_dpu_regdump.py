import sys
p = sys.argv[1] + "/bsp/modules/kernel5.15/display/dispc/dpu/dpu_lite_r2p0.c"
s = open(p).read()

old = "	DPU_REG_SET(ctx->base + REG_DPU_INT_EN, reg_val);\n}\n\nstatic void dpu_dpi_init("
assert s.count(old) == 1
new = ('	{\n		static unsigned long x669_last;\n		static int x669_cnt;\n\n'
       '		if (x669_cnt < 40 && time_after(jiffies, x669_last + HZ)) {\n'
       '			x669_last = jiffies;\n			x669_cnt++;\n'
       '			pr_info("X669DPU ctrl=%08x cfg0=%08x ints=%08x intr=%08x bg=%08x stopped=%d iftype=%d cnt=%u\\n",\n'
       '				readl(ctx->base + REG_DPU_CTRL), readl(ctx->base + REG_DPU_CFG0),\n'
       '				readl(ctx->base + REG_DPU_INT_STS), readl(ctx->base + REG_DPU_INT_RAW),\n'
       '				readl(ctx->base + REG_BG_COLOR), ctx->stopped, ctx->if_type, count);\n'
       '			pr_info("X669DPU L0 ctrl=%08x pos=%08x size=%08x crop=%08x pitch=%08x alpha=%08x addr=%08x\\n",\n'
       '				readl(ctx->base + DPU_LAY_REG(REG_LAY_CTRL, 0)),\n'
       '				readl(ctx->base + DPU_LAY_REG(REG_LAY_POS, 0)),\n'
       '				readl(ctx->base + DPU_LAY_REG(REG_LAY_SIZE, 0)),\n'
       '				readl(ctx->base + DPU_LAY_REG(REG_LAY_CROP_START, 0)),\n'
       '				readl(ctx->base + DPU_LAY_REG(REG_LAY_PITCH, 0)),\n'
       '				readl(ctx->base + DPU_LAY_REG(REG_LAY_ALPHA, 0)),\n'
       '				readl(ctx->base + DPU_LAY_PLANE_ADDR(REG_LAY_BASE_ADDR, 0, 0)));\n'
       '			pr_info("X669DPU mmu en=%08x vpn=%08x vaor_rd=%08x inv_rd=%08x minppn1=%08x ppnrng1=%08x\\n",\n'
       '				readl(ctx->base + REG_MMU_EN), readl(ctx->base + REG_MMU_VPN_RANGE),\n'
       '				readl(ctx->base + REG_MMU_VAOR_ADDR_RD), readl(ctx->base + REG_MMU_INV_ADDR_RD),\n'
       '				readl(ctx->base + REG_MMU_MIN_PPN1), readl(ctx->base + REG_MMU_PPN_RANGE1));\n'
       '		}\n	}\n') + old
s = s.replace(old, new)

# layer params every ~second (print what hardware gets), replacing exhausted counter in plane.c
old = "	info = drm_format_info(hwlayer->format);\n	if (IS_ERR_OR_NULL(info))\n	{"
assert s.count(old) == 1
new = ('	pr_info_ratelimited("X669LAYER idx=%d fmt=%08x addr=%08x pitch=%u src=%ux%u+%u+%u dst=%ux%u+%d+%d xfbc=%u planes=%d\\n",\n'
       '		hwlayer->index, hwlayer->format, (u32)hwlayer->addr[0], hwlayer->pitch[0],\n'
       '		hwlayer->src_w, hwlayer->src_h, hwlayer->src_x, hwlayer->src_y,\n'
       '		hwlayer->dst_w, hwlayer->dst_h, hwlayer->dst_x, hwlayer->dst_y, hwlayer->xfbc, hwlayer->planes);\n\n') + old
s = s.replace(old, new)
if "#include <linux/jiffies.h>" not in s:
    s = s.replace("#include <linux/delay.h>", "#include <linux/delay.h>\n#include <linux/jiffies.h>", 1)
open(p, "w").write(s)
print("ok")
