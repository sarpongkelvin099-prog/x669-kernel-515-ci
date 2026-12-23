// SPDX-License-Identifier: GPL-2.0
/* X669 bring-up only: draw the tail of the kernel log as text onto the bootloader's logo buffer
 * (reserved-memory logobuffer@9e000000, 720x1612). Format is unknown (24 or 32 bpp), so two
 * panels are drawn: panel A assumes 32bpp (stride 2880), panel B assumes 24bpp (stride 2160). */
#include <linux/init.h>
#include <linux/kthread.h>
#include <linux/delay.h>
#include <linux/sched.h>
#include <linux/io.h>
#include <linux/font.h>
#include <linux/kmsg_dump.h>
#include <linux/vmalloc.h>
#include <linux/string.h>
#include <linux/mm.h>
#include <asm/cacheflush.h>
#include <asm/sysreg.h>
#include <linux/jiffies.h>
#include <linux/cpumask.h>

#define FB_PHYS  0x9e000000UL
#define FB_SIZE  0x00ab0000UL
#define W        720
#define LINES    100
#define COLS     90
#define A_STRIDE 2880
#define B_STRIDE 2160
#define B_OFF    (918UL * B_STRIDE)

static void x_spin_ms(unsigned int ms)
{
	u64 f, t0;

	asm volatile("mrs %0, cntfrq_el0" : "=r"(f));
	t0 = read_sysreg(cntvct_el0);
	while (read_sysreg(cntvct_el0) - t0 < f / 1000 * ms)
		cpu_relax();
}

static void glyph(u8 *fb, int panel, int col, int row, unsigned char c)
{
	const u8 *g = font_vga_8x16.data + (unsigned int)c * 16;
	int y, x;

	for (y = 0; y < 16; y++) {
		u8 bits = g[y];
		int py = row * 16 + y;

		for (x = 0; x < 8; x++) {
			int px = col * 8 + x;
			u8 v = (bits & (0x80 >> x)) ? 0xff : 0x00;

			if (px >= W)
				continue;
			if (panel == 0) {
				u32 *p = (u32 *)(fb + (unsigned long)py * A_STRIDE) + px;
				*p = v ? 0xffffffff : 0xff000000;
			} else {
				u8 *p = fb + B_OFF + (unsigned long)py * B_STRIDE + px * 3;
				p[0] = p[1] = p[2] = v;
			}
		}
	}
}

#define BUFSZ  (256 * 1024)
#define MAXL   4096
#define TAIL   26   /* raw newest lines at the bottom */

static const char *const kw[] = { "ufs", "scsi", "phy", "defer", "probe", "fail", "error", "unable",
	"warn", "cannot", "timeout", "sdhci", "mmc", "regulator", "reset", "pinctrl", "pmic", "sc27",
	"panic", "BUG", "Oops", "irmware", "Wait for", "init:", "Run /", "dev", "-2 ", "-19", "-22",
	"-110", "-517", "sd ", "blk", NULL };

static bool x_match(const char *l)
{
	int i;

	if (strstr(l, "returned 0 after") || strstr(l, "] calling "))
		return false;
	for (i = 0; kw[i]; i++)
		if (strstr(l, kw[i]))
			return true;
	return false;
}

static int x_fb_thread(void *arg)
{
	struct kmsg_dump_iter it;
	u8 *fb;
	bool wb = false;
	char *buf = vzalloc(BUFSZ + 1);
	char **lines = vzalloc(sizeof(char *) * MAXL);
	const char *view[LINES];
	size_t len;
	int n, r, c, i;
	u32 seq = 0;

	if (!buf || !lines)
		return 0;
	fb = memremap(FB_PHYS, FB_SIZE, MEMREMAP_WB);
	wb = true;
	if (!fb) {
		fb = ioremap_wc(FB_PHYS, FB_SIZE);
		wb = false;
	}
	if (!fb)
		return 0;
	for (;;) {
		char *p, *e;
		char hdr[COLS + 1];
		int nv = 0, nm = 0, tailn, skip;
		u64 cv;

		len = 0;
		kmsg_dump_rewind(&it);
		kmsg_dump_get_buffer(&it, false, buf, BUFSZ, &len);
		buf[len] = 0;
		n = 0;
		p = buf;
		while (p < buf + len && n < MAXL) {
			e = strchr(p, '\n');
			if (e)
				*e = 0;
			lines[n++] = p;
			if (!e)
				break;
			p = e + 1;
		}
		/* bottom: raw newest TAIL lines; above: newest matching lines from before that */
		tailn = n < TAIL ? n : TAIL;
		{
			const char *mm[LINES];

			for (i = n - tailn - 1; i >= 0 && nm < LINES - TAIL - 1; i--)
				if (x_match(lines[i]))
					mm[nm++] = lines[i];
			view[nv++] = "";                 /* row 0 = header */
			for (i = nm - 1; i >= 0; i--)
				view[nv++] = mm[i];
			skip = LINES - nv - tailn;
			while (skip-- > 0)
				view[nv++] = "";
			for (i = n - tailn; i < n; i++)
				view[nv++] = lines[i];
		}
		asm volatile("mrs %0, cntvct_el0" : "=r"(cv));
		snprintf(hdr, sizeof(hdr), "X669FB %u n=%d m=%d jif=%lu cnt=%llu cpu=%u", ++seq, n, nm,
			 jiffies, cv >> 20, num_online_cpus());
		view[0] = hdr;
		for (r = 0; r < LINES; r++) {
			const char *s = r < nv ? view[r] : "";

			for (c = 0; c < COLS; c++) {
				unsigned char ch = *s ? (unsigned char)*s++ : ' ';

				if (ch < 32 || ch > 126)
					ch = '?';
				glyph(fb, 0, c, r, ch);
			}
		}
		if (wb)
			dcache_clean_poc((unsigned long)fb, (unsigned long)fb + FB_SIZE);
		x_spin_ms(400);
	}
	return 0;
}

static int __init x669_fb_init(void)
{
	kthread_run(x_fb_thread, NULL, "x669fb");
	return 0;
}
core_initcall(x669_fb_init);
