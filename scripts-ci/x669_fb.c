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

#define FB_PHYS  0x9e000000UL
#define FB_SIZE  0x00ab0000UL
#define W        720
#define LINES    43
#define COLS     89
#define A_STRIDE 2880
#define B_STRIDE 2160
#define B_OFF    (918UL * B_STRIDE)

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

static int x_fb_thread(void *arg)
{
	struct kmsg_dump_iter it;
	u8 *fb;
	bool wb = false;
	char *buf = vzalloc(32768 + 1);
	char *lines[LINES];
	size_t len;
	int n, r, c;
	u32 seq = 0;

	if (!buf)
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

		len = 0;
		kmsg_dump_rewind(&it);
		kmsg_dump_get_buffer(&it, false, buf, 32768, &len);
		buf[len] = 0;
		/* split into lines, keep last LINES */
		n = 0;
		p = buf;
		while (p < buf + len) {
			e = strchr(p, '\n');
			if (e)
				*e = 0;
			if (n < LINES) {
				lines[n++] = p;
			} else {
				memmove(lines, lines + 1, sizeof(lines[0]) * (LINES - 1));
				lines[LINES - 1] = p;
			}
			if (!e)
				break;
			p = e + 1;
		}
		for (r = 0; r < LINES; r++) {
			const char *s;
			int idx = r - (LINES - n);

			if (r == 0) {
				snprintf(hdr, sizeof(hdr), "X669FB %u lines=%d", ++seq, n);
				s = hdr;
			} else {
				s = (idx >= 0 && idx < n) ? lines[idx] : "";
			}
			for (c = 0; c < COLS; c++) {
				unsigned char ch = *s ? (unsigned char)*s++ : ' ';

				if (ch < 32 || ch > 126)
					ch = '?';
				glyph(fb, 0, c, r, ch);
				glyph(fb, 1, c, r, ch);
			}
		}
		if (wb)
			dcache_clean_poc((unsigned long)fb, (unsigned long)fb + FB_SIZE);
		mdelay(700); /* busy wait: do not depend on timer irqs */
		cond_resched();
	}
	return 0;
}

static int __init x669_fb_init(void)
{
	kthread_run(x_fb_thread, NULL, "x669fb");
	return 0;
}
core_initcall(x669_fb_init);
