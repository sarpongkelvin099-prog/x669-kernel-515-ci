import sys
p = sys.argv[1] + "/drivers/android/binder.c"
s = open(p).read()
s += """

/* X669 proof dump: who is waiting for whom */
#include <linux/vmalloc.h>
extern void x669_klog(const char *fmt, ...);
void x669_binder_dump(void)
{
	struct seq_file m;
	char *buf, *s, *nl;
	char proc[96] = "", thr[160] = "";
	int shown_p = 0, shown_t = 0;
	size_t sz = 2 << 20;

	buf = vzalloc(sz);
	if (!buf)
		return;
	memset(&m, 0, sizeof(m));
	m.buf = buf;
	m.size = sz;
	state_show(&m, NULL);
	buf[min(m.count, sz - 1)] = 0;
	for (s = buf; *s; s = nl) {
		nl = strchr(s, '\\n');
		if (nl)
			*nl++ = 0;
		else
			nl = s + strlen(s);
		if (!strncmp(s, "proc ", 5)) {
			strscpy(proc, s, sizeof(proc));
			shown_p = 0;
			thr[0] = 0;
			shown_t = 0;
		} else if (!strncmp(s, "  thread ", 9)) {
			strscpy(thr, s, sizeof(thr));
			shown_t = 0;
		} else if (strstr(s, "transaction")) {
			if (!shown_p) {
				x669_klog("XB %s\\n", proc);
				shown_p = 1;
			}
			if (thr[0] && !shown_t) {
				x669_klog("XB %s\\n", thr);
				shown_t = 1;
			}
			x669_klog("XB %.300s\\n", s);
		}
	}
	vfree(buf);
}
"""
open(p, "w").write(s)
print("binder dump added")
