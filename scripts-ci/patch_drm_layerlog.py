import sys
d = sys.argv[1] + "/bsp/modules/kernel5.15/display/dispc/"

# 1) dma-buf import: exporter, sg entries, address
p = d + "sprd_gem.c"
s = open(p).read()
old = "	sprd_gem->sgtb = sgtb;\n\n	if (!(strcmp(attach->dmabuf->exp_name, \"system\") &&\n	      strcmp(attach->dmabuf->exp_name, \"system-uncached\")))\n		sprd_gem->need_iommu = true;\n"
assert s.count(old) == 1
new = old + ('	pr_info("X669GEM import exp=%s nents=%u dma_addr=%pad size=%zu need_iommu=%d\\n",\n'
             '		attach->dmabuf->exp_name, sgtb->nents, &sprd_gem->dma_addr,\n'
             '		attach->dmabuf->size, sprd_gem->need_iommu);\n')
s = s.replace(old, new)
open(p, "w").write(s)

# 2) plane update: what is handed to the DPU
p = d + "sprd_plane.c"
s = open(p).read()
old = "		layer->pitch[i] = drm_state->fb->pitches[i];\n	}\n"
assert s.count(old) == 1
new = old + ('	{\n		static int x669_n;\n\n		if (x669_n++ < 80)\n'
             '			pr_info("X669PLANE idx=%d fmt=%08x addr=%llx pitch=%u src=%ux%u+%u+%u dst=%ux%u+%d+%d fbc=%u alpha=%u blend=%u\\n",\n'
             '				layer->index, layer->format,\n'
             '				(unsigned long long)layer->addr[0], layer->pitch[0],\n'
             '				layer->src_w, layer->src_h, layer->src_x, layer->src_y,\n'
             '				layer->dst_w, layer->dst_h, layer->dst_x, layer->dst_y,\n'
             '				layer->xfbc, layer->alpha, layer->blending);\n	}\n')
s = s.replace(old, new)
open(p, "w").write(s)

# 3) iommu map result
p = d + "sprd_dpu.c"
s = open(p).read()
old = "			ret = sprd_crtc_iommu_map(&dpu->dev, sprd_gem);\n			if (ret)\n				break;\n"
assert s.count(old) == 1
new = ("			ret = sprd_crtc_iommu_map(&dpu->dev, sprd_gem);\n"
       '			pr_info("X669IOMMU map ret=%d iova=%pad\\n", ret, &sprd_gem->dma_addr);\n'
       "			if (ret)\n				break;\n")
s = s.replace(old, new)
open(p, "w").write(s)
print("layerlog ok")
