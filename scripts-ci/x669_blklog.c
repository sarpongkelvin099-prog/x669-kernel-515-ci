// SPDX-License-Identifier: GPL-2.0
/* X669 bring-up only: periodically dump the kernel log into the raw partition "init_boot_b"
 * (starting at 1 MiB, first MiB untouched) so it can be read from Android on slot a.
 * Header: "X669LOG1" | u32 seq | u32 len, then text. Requires eMMC driver built in. */
#include <linux/init.h>
#include <linux/kthread.h>
#include <linux/delay.h>
#include <linux/sched.h>
#include <linux/blkdev.h>
#include <linux/genhd.h>
#include <linux/buffer_head.h>
#include <linux/kmsg_dump.h>
#include <linux/vmalloc.h>
#include <linux/string.h>
#include <linux/timekeeping.h>

#define X_LABEL   "init_boot_b"
#define X_OFF_BLK 256            /* 1 MiB in 4K blocks */
#define X_BLKS    128            /* 512 KiB window */
#define X_BYTES   (X_BLKS * 4096)
#define X_HEAD_BLK 512           /* 2 MiB: one-time snapshot of the boot log taken at ~20 s */

static void x_spin_ms(unsigned int ms)
{
	u64 f, t0;

	asm volatile("mrs %0, cntfrq_el0" : "=r"(f));
	asm volatile("mrs %0, cntvct_el0" : "=r"(t0));
	for (;;) {
		u64 c;

		asm volatile("mrs %0, cntvct_el0" : "=r"(c));
		if (c - t0 >= f / 1000 * ms)
			break;
		cpu_relax();
	}
}

static struct block_device *x_find(void)
{
	int n, k;
	dev_t d;
	struct block_device *b;
	static const char *const disks[] = { "sda", "mmcblk0" };

	/* known from the phone: /dev/block/by-name/init_boot_b -> sda45 */
	d = blk_lookup_devt("sda", 45);
	if (d) {
		b = blkdev_get_by_dev(d, FMODE_READ | FMODE_WRITE, NULL);
		if (!IS_ERR(b)) {
			if (!b->bd_meta_info || !b->bd_meta_info->volname[0] ||
			    !strcmp((char *)b->bd_meta_info->volname, X_LABEL))
				return b;
			blkdev_put(b, FMODE_READ | FMODE_WRITE);
		}
	}

	for (k = 0; k < 2; k++)
	for (n = 1; n < 96; n++) {
		d = blk_lookup_devt(disks[k], n);
		if (!d)
			continue;
		b = blkdev_get_by_dev(d, FMODE_READ | FMODE_WRITE, NULL);
		if (IS_ERR(b))
			continue;
		if (b->bd_meta_info && !strcmp((char *)b->bd_meta_info->volname, X_LABEL))
			return b;
		blkdev_put(b, FMODE_READ | FMODE_WRITE);
	}
	return NULL;
}

static int x_thread(void *arg)
{
	struct block_device *b = NULL;
	struct kmsg_dump_iter it;
	char *buf;
	size_t len;
	u32 seq = 0;
	bool head_done = false;
	int i;

	buf = vzalloc(X_BYTES);
	if (!buf)
		return 0;
	while (!(b = x_find()))
		x_spin_ms(500);
	pr_info("X669BLK: found %s, logging\n", X_LABEL);
	set_blocksize(b, 4096);
	for (;;) {
		bool head = !head_done && ktime_get_boottime_seconds() >= 20 &&
			    bdev_nr_sectors(b) * 512 >= (2ULL << 20) + X_BYTES;

		memset(buf, 0, X_BYTES);
		kmsg_dump_rewind(&it);
		len = 0;
		kmsg_dump_get_buffer(&it, false, buf + 16, X_BYTES - 16, &len);
		memcpy(buf, head ? "X669HEAD" : "X669LOG1", 8);
		*(u32 *)(buf + 8) = ++seq;
		*(u32 *)(buf + 12) = (u32)len;
		for (i = 0; i < (int)((len + 16 + 4095) / 4096); i++) {
			struct buffer_head *bh = __getblk(b, (head ? X_HEAD_BLK : X_OFF_BLK) + i, 4096);

			if (!bh)
				continue;
			lock_buffer(bh);
			memcpy(bh->b_data, buf + i * 4096, 4096);
			set_buffer_uptodate(bh);
			mark_buffer_dirty(bh);
			unlock_buffer(bh);
			sync_dirty_buffer(bh);
			brelse(bh);
		}
		if (head) {
			head_done = true;
			continue;   /* now write the normal rolling tail right away */
		}
		x_spin_ms(1500);
	}
	return 0;
}

static int __init x669_blklog_init(void)
{
	kthread_run(x_thread, NULL, "x669blklog");
	return 0;
}
late_initcall(x669_blklog_init);
