import sys
p = sys.argv[1] + "/bsp/modules/kernel5.15/display/dispc/dpu/dpu_r5p0.c"
s = open(p).read()

# 1) register dump after the flip has been triggered
old = "	/* update trigger and wait */\n	dpu_update_and_wait(ctx);\n\n	if (dpu_secure_detect(ctx, false, state->layer.secure_en))"
assert s.count(old) == 1, s.count(old)
new = ('	/* update trigger and wait */\n	dpu_update_and_wait(ctx);\n\n'
       '	{\n		static unsigned long x669_last;\n		static int x669_cnt;\n\n'
       '		if (x669_cnt < 40 && time_after(jiffies, x669_last + HZ)) {\n'
       '			int x_k;\n\n'
       '			x669_last = jiffies;\n			x669_cnt++;\n'
       '			pr_info("X669DPU ctrl=%08x cfg0=%08x ints=%08x intr=%08x bg=%08x stopped=%d iftype=%d cnt=%u secure=%d fastcall=%d\\n",\n'
       '				readl(ctx->base + REG_DPU_CTRL), readl(ctx->base + REG_DPU_CFG0),\n'
       '				readl(ctx->base + REG_DPU_INT_STS), readl(ctx->base + REG_DPU_INT_RAW),\n'
       '				readl(ctx->base + REG_BG_COLOR), ctx->stopped, ctx->if_type, count,\n'
       '				state->layer.secure_en, ctx->fastcall_en);\n'
       '			for (x_k = 0; x_k < 3; x_k++)\n'
       '				pr_info("X669DPU L%d ctrl=%08x pos=%08x size=%08x crop=%08x pitch=%08x alpha=%08x addr=%08x\\n", x_k,\n'
       '					readl(ctx->base + DPU_LAY_REG(REG_LAY_CTRL, x_k)),\n'
       '					readl(ctx->base + DPU_LAY_REG(REG_LAY_POS, x_k)),\n'
       '					readl(ctx->base + DPU_LAY_REG(REG_LAY_SIZE, x_k)),\n'
       '					readl(ctx->base + DPU_LAY_REG(REG_LAY_CROP_START, x_k)),\n'
       '					readl(ctx->base + DPU_LAY_REG(REG_LAY_PITCH, x_k)),\n'
       '					readl(ctx->base + DPU_LAY_REG(REG_LAY_ALPHA, x_k)),\n'
       '					readl(ctx->base + DPU_LAY_PLANE_ADDR(REG_LAY_BASE_ADDR, x_k, 0)));\n'
       '			pr_info("X669MMU 800=%08x 804=%08x 808=%08x 80c=%08x 810=%08x 814=%08x 818=%08x 81c=%08x\\n",\n'
       '				readl(ctx->base + 0x800), readl(ctx->base + 0x804), readl(ctx->base + 0x808),\n'
       '				readl(ctx->base + 0x80c), readl(ctx->base + 0x810), readl(ctx->base + 0x814),\n'
       '				readl(ctx->base + 0x818), readl(ctx->base + 0x81c));\n'
       '			pr_info("X669MMU 820=%08x 840=%08x 844=%08x 848=%08x 850=%08x 854=%08x 860=%08x 8a8=%08x 8ac=%08x\\n",\n'
       '				readl(ctx->base + 0x820), readl(ctx->base + 0x840), readl(ctx->base + 0x844),\n'
       '				readl(ctx->base + 0x848), readl(ctx->base + 0x850), readl(ctx->base + 0x854),\n'
       '				readl(ctx->base + 0x860), readl(ctx->base + REG_DPU_MMU_INT_STS),\n'
       '				readl(ctx->base + REG_DPU_MMU_INT_RAW));\n'
       '		}\n	}\n\n'
       '	if (dpu_secure_detect(ctx, false, state->layer.secure_en))')
s = s.replace(old, new)

# 2) what dpu_layer is handed
old = "	if (!ctx->fastcall_en) {\n		if (hwlayer->secure_en || ctx->secure_debug) {\n			/* transfer layer date"
assert s.count(old) == 1, s.count(old)
new = ('	pr_info_ratelimited("X669LAYER idx=%d fmt=%08x addr=%08x pitch=%u src=%ux%u+%u+%u dst=%ux%u+%d+%d xfbc=%u planes=%d ctrl=%08x\\n",\n'
       '		hwlayer->index, hwlayer->format, (u32)hwlayer->addr[0], hwlayer->pitch[0],\n'
       '		hwlayer->src_w, hwlayer->src_h, hwlayer->src_x, hwlayer->src_y,\n'
       '		hwlayer->dst_w, hwlayer->dst_h, hwlayer->dst_x, hwlayer->dst_y, hwlayer->xfbc, hwlayer->planes, tmp.ctrl);\n\n') + old
s = s.replace(old, new)
if "#include <linux/jiffies.h>" not in s:
    s = s.replace("#include <linux/delay.h>", "#include <linux/delay.h>\n#include <linux/jiffies.h>", 1)
open(p, "w").write(s)
print("ok")
