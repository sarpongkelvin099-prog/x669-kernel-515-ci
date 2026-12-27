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
#include <linux/notifier.h>
#include <linux/limits.h>
#include <linux/atomic.h>
#include <linux/panic_notifier.h>
#include <linux/slab.h>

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

#define BUFSZ  (1024 * 1024)
#define MAXL   16384
#define LOGOFF 0x600000UL   /* raw log copy inside the logo buffer, readable from Android */
#define TAIL   26   /* raw newest lines at the bottom */
#define PIN    56   /* rows reserved for the first oops/panic block */

static const char *const kw[] = { "ufs", "scsi", "phy", "defer", "probe", "fail", "error", "unable",
	"Unable", "warn", "cannot", "timeout", "sdhci", "mmc", "regulator", "reset", "pinctrl", "pmic",
	"sc27", "panic", "BUG", "Oops", "irmware", "Wait for", "init:", "Run /", "-2 ", "-19", "-22",
	"-110", "-517", "sd ", "blk", "Mem abort", "ESR", "pc :", "lr :", "Fatal", "Code:", NULL };

static bool x_match(const char *l)
{
	int i;

	if (strstr(l, "returned 0 after") || strstr(l, "calling  ") || strstr(l, "] calling "))
		return false;
	for (i = 0; kw[i]; i++)
		if (strstr(l, kw[i]))
			return true;
	return false;
}

struct x_ctx {
	char *buf;
	char **lines;
};

static u8 *x_fb;
static bool x_wb;
static u32 x_seq;
static struct x_ctx x_main, x_pan;
static atomic_t x_dead = ATOMIC_INIT(0);

static bool x_is_start(const char *l)
{
	return strstr(l, "Unable to handle") || strstr(l, "Internal error") ||
	       strstr(l, "BUG:") || strstr(l, "Kernel panic") || strstr(l, "Mem abort info");
}

static void x_render(struct x_ctx *cx, const char *tag)
{
	struct kmsg_dump_iter it;
	const char *view[LINES];
	const char *mm[LINES];
	char hdr[COLS + 1];
	char *buf = cx->buf, **lines = cx->lines, *p, *e;
	size_t len = 0;
	int n = 0, r, c, i, nv = 0, nm = 0, tailn, skip, start = -1, pinrows = 0, lim, from;
	u64 cv;

	kmsg_dump_rewind(&it);
	kmsg_dump_get_buffer(&it, false, buf, BUFSZ, &len);
	buf[len] = 0;
	/* raw copy of the whole log into the unused tail of the logo buffer: "X669LOG2" seq len text */
	if (len < FB_SIZE - LOGOFF - 16) {
		u32 *h = (u32 *)(x_fb + LOGOFF);

		memcpy(x_fb + LOGOFF + 16, buf, len);
		h[1] = x_seq + 1;
		h[2] = (u32)len;
		memcpy(x_fb + LOGOFF, "X669LOG2", 8);
		if (x_wb)
			dcache_clean_poc((unsigned long)x_fb + LOGOFF,
					 (unsigned long)x_fb + LOGOFF + 16 + len);
	}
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
	for (i = 0; i < n; i++)
		if (x_is_start(lines[i])) {
			start = i;
			break;
		}
	if (start > 0 && !strstr(lines[start], "Unable to handle"))
		for (i = start - 1; i >= 0 && i >= start - 14; i--)
			if (strstr(lines[i], "Unable to handle")) {
				start = i;
				break;
			}
	tailn = n < TAIL ? n : TAIL;
	if (start >= 0) {
		pinrows = n - start < PIN ? n - start : PIN;
		from = start - 1;
	} else {
		from = n - tailn - 1;
	}
	lim = LINES - 1 - pinrows - tailn;
	if (lim < 0)
		lim = 0;
	for (i = from; i >= 0 && nm < lim; i--)
		if (x_match(lines[i]))
			mm[nm++] = lines[i];
	view[nv++] = "";
	for (i = nm - 1; i >= 0; i--)
		view[nv++] = mm[i];
	for (i = 0; i < pinrows; i++)
		view[nv++] = lines[start + i];
	skip = LINES - nv - tailn;
	while (skip-- > 0)
		view[nv++] = "";
	for (i = n - tailn; i < n; i++)
		view[nv++] = lines[i];
	asm volatile("mrs %0, cntvct_el0" : "=r"(cv));
	snprintf(hdr, sizeof(hdr), "X669FB%s %u n=%d m=%d pin=%d jif=%lu cnt=%llu cpu=%u", tag, ++x_seq,
		 n, nm, start, jiffies, cv >> 20, num_online_cpus());
	view[0] = hdr;
	for (r = 0; r < LINES; r++) {
		const char *s = r < nv ? view[r] : "";

		for (c = 0; c < COLS; c++) {
			unsigned char ch = *s ? (unsigned char)*s++ : ' ';

			if (ch < 32 || ch > 126)
				ch = '?';
			glyph(x_fb, 0, c, r, ch);
		}
	}
	if (x_wb)
		dcache_clean_poc((unsigned long)x_fb, (unsigned long)x_fb + FB_SIZE);
}

static int x_panic_cb(struct notifier_block *nb, unsigned long ev, void *data)
{
	if (x_fb && x_pan.buf && atomic_cmpxchg(&x_dead, 0, 1) == 0)
		x_render(&x_pan, "P");
	return NOTIFY_DONE;
}

static struct notifier_block x_panic_nb = { .notifier_call = x_panic_cb, .priority = INT_MAX };

static int x_fb_thread(void *arg)
{
	x_main.buf = vzalloc(BUFSZ + 1);
	x_main.lines = vzalloc(sizeof(char *) * MAXL);
	x_pan.buf = vzalloc(BUFSZ + 1);
	x_pan.lines = vzalloc(sizeof(char *) * MAXL);
	if (!x_main.buf || !x_main.lines || !x_pan.buf || !x_pan.lines)
		return 0;
	x_fb = memremap(FB_PHYS, FB_SIZE, MEMREMAP_WB);
	x_wb = true;
	if (!x_fb) {
		x_fb = ioremap_wc(FB_PHYS, FB_SIZE);
		x_wb = false;
	}
	if (!x_fb)
		return 0;
	atomic_notifier_chain_register(&panic_notifier_list, &x_panic_nb);
	for (;;) {
		if (atomic_read(&x_dead))
			return 0;
		x_render(&x_main, "");
		x_spin_ms(400);
	}
	return 0;
}

static int __init x669_fb_init(void)
{
	/* on-screen log disabled (logs are read from the partition now) */
	return 0;
	kthread_run(x_fb_thread, NULL, "x669fb");
	return 0;
}
core_initcall(x669_fb_init);
