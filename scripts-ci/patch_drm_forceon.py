import sys
p = sys.argv[1] + "/bsp/modules/kernel5.15/display/dispc/sprd_drm.c"
s = open(p).read()

s = s.replace("#include <drm/drm_atomic_helper.h>\n",
              "#include <drm/drm_atomic.h>\n#include <drm/drm_atomic_uapi.h>\n#include <drm/drm_atomic_helper.h>\n#include <drm/drm_modeset_lock.h>\n", 1)

helper = r'''
/*
 * Stock 5.4 kernel left the CRTC active from the bootloader handover; the
 * stock HWC only does plane commits (never enables the CRTC), so with this
 * driver the screen stays off ("requesting event but off").  Enable the
 * CRTC + connector once with the preferred mode, like fbdev would.
 */
static struct drm_device *x669_drm;

static void x669_en_fn(struct work_struct *w)
{
	struct drm_device *drm = x669_drm;
	struct drm_connector *c = NULL, *conn;
	struct drm_connector_list_iter it;
	struct drm_crtc *crtc;
	struct drm_display_mode *mode;
	struct drm_atomic_state *st;
	struct drm_modeset_acquire_ctx ctx;
	struct drm_crtc_state *cs;
	struct drm_connector_state *cns;
	int ret;

	drm_connector_list_iter_begin(drm, &it);
	drm_for_each_connector_iter(conn, &it) {
		c = conn;
		break;
	}
	drm_connector_list_iter_end(&it);
	crtc = drm_crtc_from_index(drm, 0);
	if (!c || !crtc) {
		pr_info("x669: forced enable: no connector/crtc\n");
		return;
	}
	drm_helper_probe_single_connector_modes(c, 4096, 4096);
	mode = list_first_entry_or_null(&c->modes, struct drm_display_mode, head);
	if (!mode) {
		pr_info("x669: forced enable: no mode\n");
		return;
	}
	st = drm_atomic_state_alloc(drm);
	if (!st)
		return;
	drm_modeset_acquire_init(&ctx, 0);
	st->acquire_ctx = &ctx;
retry:
	cs = drm_atomic_get_crtc_state(st, crtc);
	ret = PTR_ERR_OR_ZERO(cs);
	if (!ret)
		ret = drm_atomic_set_mode_for_crtc(cs, mode);
	if (!ret) {
		cs->active = true;
		cns = drm_atomic_get_connector_state(st, c);
		ret = PTR_ERR_OR_ZERO(cns);
		if (!ret)
			ret = drm_atomic_set_crtc_for_connector(cns, crtc);
	}
	if (!ret)
		ret = drm_atomic_commit(st);
	if (ret == -EDEADLK) {
		drm_atomic_state_clear(st);
		drm_modeset_backoff(&ctx);
		goto retry;
	}
	drm_atomic_state_put(st);
	drm_modeset_drop_locks(&ctx);
	drm_modeset_acquire_fini(&ctx);
	pr_info("x669: forced display enable ret=%d mode=%s\n", ret, mode->name);
}

static DECLARE_DELAYED_WORK(x669_en_work, x669_en_fn);

'''
key = "static int sprd_drm_bind("
assert s.count(key) == 1
s = s.replace(key, helper + key)

old = "	kthread_init_work(&sprd->post_work, sprd_commit_work);\n\n	return 0;\n"
assert s.count(old) == 1
s = s.replace(old, "	kthread_init_work(&sprd->post_work, sprd_commit_work);\n\n"
              "	x669_drm = drm;\n	schedule_delayed_work(&x669_en_work, 3 * HZ);\n\n	return 0;\n")
open(p, "w").write(s)
print("forceon ok")
