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
#include <linux/kmod.h>
#include <linux/namei.h>
#include <linux/fs.h>
#include <linux/fcntl.h>
#include <linux/ktime.h>

#define X_LABEL   "init_boot_b"
#define X_OFF_BLK 256            /* 1 MiB in 4K blocks */
#define X_BLKS    128            /* 512 KiB window */
#define X_BYTES   (X_BLKS * 4096)
#define X_FAST_BLK 768           /* 3 MiB: 32 KiB newest log, rewritten every ~20 ms during the first 30 s (hang finder) */
#define X_FAST_BYTES (32 * 1024)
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
	bool head_done = false, mid_done = false, late_done = false;
	int i;

	buf = vzalloc(X_BYTES);
	if (!buf)
		return 0;
	while (!(b = x_find()))
		x_spin_ms(500);
	pr_info("X669BLK: found %s, logging\n", X_LABEL);
	set_blocksize(b, 4096);
	for (;;) {
		bool head;
		bool fast = ktime_get_boottime_seconds() < 30 &&
			    bdev_nr_sectors(b) * 512 >= (3ULL << 20) + X_FAST_BYTES;

		if (fast) {
			static u32 last_len;
			static u64 last_sum;
			u64 sum = 0;
			int j, nb;

			memset(buf, 0, X_FAST_BYTES);
			kmsg_dump_rewind(&it);
			len = 0;
			kmsg_dump_get_buffer(&it, false, buf + 16, X_FAST_BYTES - 16, &len);
			for (j = 0; j < 64 && j < (int)len; j++)
				sum = sum * 131 + (u8)buf[16 + len - 1 - j];
			if (len != last_len || sum != last_sum) {
				last_len = len;
				last_sum = sum;
				memcpy(buf, "X669FAST", 8);
				*(u32 *)(buf + 8) = ++seq;
				*(u32 *)(buf + 12) = (u32)len;
				nb = (len + 16 + 4095) / 4096;
				for (j = 0; j < nb; j++) {
					struct buffer_head *bh = __getblk(b, X_FAST_BLK + j, 4096);

					if (!bh)
						continue;
					lock_buffer(bh);
					memcpy(bh->b_data, buf + j * 4096, 4096);
					set_buffer_uptodate(bh);
					mark_buffer_dirty(bh);
					unlock_buffer(bh);
					sync_dirty_buffer(bh);
					brelse(bh);
				}
			}
			x_spin_ms(15);
			continue;
		}
		head = !head_done && ktime_get_boottime_seconds() >= 20 &&
			    bdev_nr_sectors(b) * 512 >= (2ULL << 20) + X_BYTES;

		{
			bool mid = !mid_done && ktime_get_boottime_seconds() >= 70 &&
				   bdev_nr_sectors(b) * 512 >= (6ULL << 20) + X_BYTES;
			bool late = !late_done && ktime_get_boottime_seconds() >= 200 &&
				    bdev_nr_sectors(b) * 512 >= (7ULL << 20) + X_BYTES;

			if ((mid || late) && !head) {
				int blk = late ? 1792 : 1536;

				memset(buf, 0, X_BYTES);
				kmsg_dump_rewind(&it);
				len = 0;
				kmsg_dump_get_buffer(&it, false, buf + 16, X_BYTES - 16, &len);
				memcpy(buf, late ? "X669LATE" : "X669MID\0", 8);
				*(u32 *)(buf + 8) = ++seq;
				*(u32 *)(buf + 12) = (u32)len;
				for (i = 0; i < (int)((len + 16 + 4095) / 4096); i++) {
					struct buffer_head *bh = __getblk(b, blk + i, 4096);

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
				if (late)
					late_done = true;
				else
					mid_done = true;
				continue;
			}
		}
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

extern char x669_abort_buf[];
extern int x669_abort_len;

static int x_lc_thread(void *arg)
{
	struct block_device *b;
	char *buf;
	int last = -1, i;

	buf = vzalloc(512 * 1024);
	if (!buf)
		return 0;
	while (!(b = x_find()))
		msleep(500);
	set_blocksize(b, 4096);
	for (;;) {
		int len = READ_ONCE(x669_abort_len);

		msleep(1500);
		if (len == last)
			continue;
		last = len;
		memset(buf, 0, 512 * 1024);
		scnprintf(buf, 32, "X669ABRT1 len=%d\n", len);
		memcpy(buf + 32, x669_abort_buf, min(len, 512 * 1024 - 32));
		for (i = 0; i < 128; i++) {
			struct buffer_head *bh = __getblk(b, 1280 + i, 4096);

			if (!bh)
				continue;
			lock_buffer(bh);
			memcpy(bh->b_data, buf + i * 4096, 4096);
			set_buffer_uptodate(bh);
			mark_buffer_dirty(bh);
			unlock_buffer(bh);
			sync_dirty_buffer(bh);
			brelse(bh);
			if ((i + 1) * 4096 >= len + 32)
				break;
		}
	}
	return 0;
}

static int __init x669_blklog_init(void)
{
	kthread_run(x_thread, NULL, "x669blklog");
	kthread_run(x_lc_thread, NULL, "x669lc");
	return 0;
}
late_initcall(x669_blklog_init);
