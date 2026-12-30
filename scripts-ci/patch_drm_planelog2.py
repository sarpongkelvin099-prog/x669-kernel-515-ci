import sys
d = sys.argv[1] + "/bsp/modules/kernel5.15/display/dispc/"

# commit_tail: per-plane/crtc state seen by the helper
p = d + "sprd_drm.c"
s = open(p).read()
old = "	drm_atomic_helper_commit_planes(dev, old_state,\n					DRM_PLANE_COMMIT_ACTIVE_ONLY);\n"
assert s.count(old) == 1
new = ('	{\n		static int x669_ct;\n		struct drm_plane *x_pl;\n		struct drm_plane_state *x_ops, *x_nps;\n		struct drm_crtc *x_cr;\n		struct drm_crtc_state *x_ocs, *x_ncs;\n		int x_i;\n\n'
       '		if (x669_ct++ < 60) {\n'
       '			for_each_oldnew_crtc_in_state(old_state, x_cr, x_ocs, x_ncs, x_i)\n'
       '				pr_info("X669CT crtc%d enable=%d active=%d changed=%d\\n", x_cr->index, x_ncs->enable, x_ncs->active, x_ncs->active_changed);\n'
       '			for_each_oldnew_plane_in_state(old_state, x_pl, x_ops, x_nps, x_i)\n'
       '				pr_info("X669CT plane%d fb=%d crtc=%d vis=%d\\n", x_pl->index, x_nps->fb ? (int)x_nps->fb->base.id : -1, x_nps->crtc ? (int)x_nps->crtc->index : -1, x_nps->visible);\n'
       '		}\n	}\n') + old
s = s.replace(old, new)
open(p, "w").write(s)

# plane update entry + early returns
p = d + "sprd_plane.c"
s = open(p).read()
old = "	if (!drm_state->fb)\n		return;\n\n	if (drm_plane->state->crtc->state->active_changed) {\n"
assert s.count(old) == 1
new = ('	pr_info("X669PU enter plane=%d fb=%d active_changed=%d pallete=%d\\n", plane->index, drm_state->fb ? 1 : 0,\n'
       '		drm_state->crtc ? drm_state->crtc->state->active_changed : -1, layer->pallete_en);\n') + old
s = s.replace(old, new)
open(p, "w").write(s)

# dpu flush
p = d + "sprd_dpu.c"
s = open(p).read()
old = "	if (crtc->pending_planes && !dpu->ctx.flip_pending) {\n"
assert s.count(old) == 1
new = '	pr_info("X669FLUSH pending=%d flip_pending=%d\\n", crtc->pending_planes, dpu->ctx.flip_pending);\n' + old
s = s.replace(old, new)
open(p, "w").write(s)
print("ok")
