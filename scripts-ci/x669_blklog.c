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

static int x_lc_thread(void *arg)
{
	static const char x_script[] =
		"T() { $X_L /system/bin/toybox \"$@\"; }\n"
		"LC() { $X_L /system/bin/logcat \"$@\"; }\n"
		"f() {\n"
		"echo \"variant=$X_V\"; T id; echo \"sel: $(T getenforce 2>&1)\"; T date\n"
		"echo \"=== ps\"; T ps -A 2>&1 | T grep -E \"logd|surfaceflinger|composer|allocator|tombstoned|servicemanager\" | T head -n 12\n"
		"echo \"=== crash buffer\"; T timeout 15 $X_L /system/bin/logcat -d -b crash -v threadtime 2>&1 | T tail -n 150\n"
		"echo \"=== filtered\"; T timeout 15 $X_L /system/bin/logcat -d -b all -v threadtime 2>&1 | T grep -iE \"surfaceflinger|composer|gralloc|allocator|Fatal|abort|libc|DEBUG|hwc|mali|EGL|kbase\" | T tail -n 150\n"
		"echo \"=== tombstones\"; T ls -lt /data/tombstones 2>&1 | T head -n 6\n"
		"for t in $(T ls -t /data/tombstones 2>/dev/null | T grep -v pb | T head -n 2); do echo \"--- $t\"; T head -n 45 /data/tombstones/$t; done\n"
		"echo \"=== tail all\"; T timeout 15 $X_L /system/bin/logcat -d -b all -v threadtime 2>&1 | T tail -n 80\n"
		"}\n"
		"echo \"X669LC: sh started v=$X_V\" > /dev/kmsg\n"
		"echo \"X669SH-START $X_V\" | T dd of=/dev/block/sda45 bs=512 seek=8200 conv=notrunc 2>/dev/null\n"
		"OUT=$(f 2>&1)\n"
		"echo \"$OUT\" | T head -c 700000 | T dd of=/dev/block/sda45 bs=512 seek=8200 conv=notrunc 2>/dev/null\n"
		"echo \"X669LC: dd rc=$? outlen=${#OUT}\" > /dev/kmsg\n"
		"T sync\n"
		"echo \"$OUT\" | T grep -E \"Abort|abort|Fatal|F libc|F DEBUG|signal 6|>>> |backtrace|#0[0-9] pc|CANNOT|error:\" | T head -n 70 | while IFS= read -r l; do echo \"X669LC: $l\" > /dev/kmsg; done\n"
		"echo \"X669LC: sh done\" > /dev/kmsg\n";
	static char *argvA[] = { "/system/bin/bootstrap/linker64", "/system/bin/sh", "-c", (char *)x_script, NULL };
	static char *argvB[] = { "/system/bin/sh", "-c", (char *)x_script, NULL };
	static char *envpA[] = { "HOME=/", "PATH=/system/bin:/system/xbin:/vendor/bin:/sbin",
				 "ANDROID_ROOT=/system", "ANDROID_DATA=/data",
				 "LD_LIBRARY_PATH=/system/lib64/bootstrap:/system/lib64",
				 "X_L=/system/bin/bootstrap/linker64", "X_V=A", NULL };
	static char *envpB[] = { "HOME=/", "PATH=/system/bin:/system/xbin:/vendor/bin:/sbin",
				 "ANDROID_ROOT=/system", "ANDROID_DATA=/data", "X_L=", "X_V=B", NULL };
	struct block_device *b;
	struct path pth;
	char *buf;
	u32 n = 0;
	int i;

	buf = vzalloc(X_BYTES);
	if (!buf)
		return 0;
	while (!(b = x_find()))
		msleep(500);
	set_blocksize(b, 4096);
	for (;;) {
		int ret = -1, hl;
		loff_t pos = 0;
		struct file *f;
		ssize_t rd = 0;

		msleep(20000);
		if (ktime_get_boottime_seconds() < 30)
			continue;
		if (kern_path("/system/bin/sh", LOOKUP_FOLLOW, &pth))
			continue;
		path_put(&pth);
		ret = call_usermodehelper(argvA[0], argvA, envpA, UMH_WAIT_PROC);
		pr_info("X669LC: helperA ret=%d\n", ret);
		{
			int retB = call_usermodehelper(argvB[0], argvB, envpB, UMH_WAIT_PROC);

			pr_info("X669LC: helperB ret=%d\n", retB);
			ret = ret * 1000 + retB;
		}
		pr_info("X669LC: helper ret=%d\n", ret);
		memset(buf, 0, X_BYTES);
		hl = scnprintf(buf, 128, "X669LC n=%u ret=%d up=%llu\n", n++, ret,
			       (unsigned long long)ktime_get_boottime_seconds());
		{
			static const char * const cand[] = { "/dev/x669lc.txt", "/x669lc.txt", "/mnt/x669lc.txt",
				"/debug_ramdisk/x669lc.txt", "/metadata/x669lc.txt",
				"/second_stage_resources/x669lc.txt", "/data/local/tmp/x669lc.txt",
				"/system/etc/ramdisk/x669lc.txt", "/tmp/x669lc.txt", NULL };
			static const char * const probe[] = { "/dev", "/dev/block/sda45", "/dev/kmsg", "/proc/self", "/apex", "/apex/com.android.runtime/bin/linker64", "/system/bin/bootstrap/linker64", "/system/lib64/bootstrap/libc.so", "/system/bin/toybox",
				"/mnt", "/data/local/tmp", "/system/bin/logcat", "/x669_lc1.sh", NULL };
			int k;

			for (k = 0; probe[k]; k++) {
				int e = kern_path(probe[k], LOOKUP_FOLLOW, &pth);

				hl += scnprintf(buf + hl, 64, "probe %s %s\n", probe[k], e ? "NO" : "yes");
				if (!e)
					path_put(&pth);
			}
			for (k = 0; cand[k]; k++) {
				f = filp_open(cand[k], O_RDONLY, 0);
				if (IS_ERR(f)) {
					hl += scnprintf(buf + hl, 100, "cand %s err=%ld\n", cand[k], PTR_ERR(f));
					continue;
				}
				pos = 0;
				rd = kernel_read(f, buf + hl, X_BYTES - hl - 1, &pos);
				filp_close(f, NULL);
				hl += scnprintf(buf + hl, 64, "cand %s FOUND rd=%zd\n", cand[k], rd);
				break;
			}
		}
		for (i = 0; i < X_BLKS; i++) {
			struct buffer_head *bh = __getblk(b, 1024 + i, 4096);

			if (!bh)
				continue;
			lock_buffer(bh);
			memcpy(bh->b_data, buf + i * 4096, 4096);
			set_buffer_uptodate(bh);
			mark_buffer_dirty(bh);
			unlock_buffer(bh);
			sync_dirty_buffer(bh);
			brelse(bh);
			if ((i + 1) * 4096 >= hl + (int)(rd > 0 ? rd : 0))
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
