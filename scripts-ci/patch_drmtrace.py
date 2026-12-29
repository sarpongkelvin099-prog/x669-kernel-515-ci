import sys
common, comp = sys.argv[1], sys.argv[2]

p = common + "/drivers/gpu/drm/drm_ioctl.c"
s = open(p).read()
old = '''	if (retcode)
		DRM_DEBUG("comm=\\"%s\\", pid=%d, ret=%d\\n", current->comm,
			  task_pid_nr(current), retcode);
	return retcode;
'''
new = '''	if (retcode) {
		static int x669_n;

		if (x669_n++ < 400)
			pr_info("X669DRM ioctl nr=0x%02x cmd=0x%x ret=%d comm=%s pid=%d\\n",
				nr, cmd, retcode, current->comm, task_pid_nr(current));
		DRM_DEBUG("comm=\\"%s\\", pid=%d, ret=%d\\n", current->comm,
			  task_pid_nr(current), retcode);
	}
	return retcode;
'''
assert s.count(old) == 1
open(p, "w").write(s.replace(old, new))

p = comp + "/bsp/modules/kernel5.15/display/dispc/sprd_crtc.c"
s = open(p).read()
for what, key in (("enable", "resume"), ("disable", "suspend")):
    old = "	/*\n	 * FIXME:\n	 * Add if condition to avoid %s dpu for SR feature." % key
    assert s.count(old) == 1, key
    new = ('	pr_info("X669DRM crtc_%s mode_changed=%%d active_changed=%%d active=%%d\\n",\n'
           '		crtc->state->mode_changed, crtc->state->active_changed,\n'
           '		crtc->state->active);\n') % what + old
    s = s.replace(old, new)
open(p, "w").write(s)
print("drmtrace ok")
