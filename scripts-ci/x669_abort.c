// SPDX-License-Identifier: GPL-2.0
/* X669 bring-up: report where a SIGABRT of a graphics process came from.
 * Prints a frame-pointer backtrace (file+offset) and printable strings found
 * on the user stack (bionic's abort message buffer usually lives there). */
#include <linux/sched.h>
#include <linux/sched/mm.h>
#include <linux/mm.h>
#include <linux/uaccess.h>
#include <linux/dcache.h>
#include <linux/file.h>
#include <linux/printk.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/ptrace.h>
#include <asm/ptrace.h>
#include <linux/spinlock.h>
#include <linux/stdarg.h>
#include <linux/timekeeping.h>
#include <linux/export.h>

#define XA_BUFSZ (64 * 1024)
char x669_abort_buf[XA_BUFSZ];
int x669_abort_len;
static DEFINE_SPINLOCK(xa_lock);

static void xa_logv(const char *fmt, va_list ap)
{
	char tmp[400];
	unsigned long fl;
	int l;

	l = vscnprintf(tmp, sizeof(tmp), fmt, ap);
	pr_err("%s", tmp);
	spin_lock_irqsave(&xa_lock, fl);
	if (x669_abort_len + l < XA_BUFSZ) {
		memcpy(x669_abort_buf + x669_abort_len, tmp, l);
		x669_abort_len += l;
	}
	spin_unlock_irqrestore(&xa_lock, fl);
}

static void xa_log(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	xa_logv(fmt, ap);
	va_end(ap);
}

void x669_klog(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	xa_logv(fmt, ap);
	va_end(ap);
}
EXPORT_SYMBOL_GPL(x669_klog);

#define XA_STACK (24 * 1024)
#define XA_MAX_REPORTS 10 /* unused */

static atomic_t xa_count __maybe_unused = ATOMIC_INIT(0);

static void xa_vma(unsigned long addr, char *out, int len)
{
	struct mm_struct *mm = current->mm;
	struct vm_area_struct *vma;

	snprintf(out, len, "?");
	if (!mm)
		return;
	mmap_read_lock(mm);
	vma = find_vma(mm, addr);
	if (vma && vma->vm_start <= addr) {
		if (vma->vm_file) {
			char *tmp = kmalloc(256, GFP_KERNEL);

			if (tmp) {
				char *p = d_path(&vma->vm_file->f_path, tmp, 256);

				if (!IS_ERR(p))
					snprintf(out, len, "%s+0x%lx", p,
						 (addr - vma->vm_start) +
						 (vma->vm_pgoff << PAGE_SHIFT));
				kfree(tmp);
			}
		} else {
			snprintf(out, len, "[anon %lx-%lx]", vma->vm_start, vma->vm_end);
		}
	}
	mmap_read_unlock(mm);
}

void x669_abort_report(int sig)
{
	struct pt_regs *regs = task_pt_regs(current);
	char *buf, *line;
	unsigned long fp, sp, pc, lr;
	int i, run, n = 0;
	u64 frame[2];
	u32 f32[2];
	int compat = 0;

	if (!regs || !user_mode(regs) || !current->mm)
		return;
	xa_log("X669ABRT: sig%d up=%llu pid=%d tid=%d comm=%s\n", sig,
	       (unsigned long long)ktime_get_boottime_seconds(),
	       task_tgid_nr(current), task_pid_nr(current), current->comm);
	{
		/* detailed report: at most 3 per distinct (pid-independent) comm */
		static char xa_comm[48][16];
		static int xa_cnt[48], xa_n;
		unsigned long fl;
		int k, hit = -1, ok = 0;

		spin_lock_irqsave(&xa_lock, fl);
		for (k = 0; k < xa_n; k++)
			if (!strncmp(xa_comm[k], current->comm, 15))
				hit = k;
		if (hit < 0 && xa_n < 48) {
			hit = xa_n++;
			strscpy(xa_comm[hit], current->comm, 16);
		}
		if (hit >= 0 && xa_cnt[hit] < 3) {
			xa_cnt[hit]++;
			ok = 1;
		}
		spin_unlock_irqrestore(&xa_lock, fl);
		if (!ok)
			return;
	}

	buf = kmalloc(XA_STACK, GFP_KERNEL);
	line = kmalloc(512, GFP_KERNEL);
	if (!buf || !line)
		goto out;

	if (compat_user_mode(regs)) {
		pc = regs->pc;
		lr = regs->regs[14];
		fp = regs->regs[11];
		sp = regs->regs[13];
		compat = 1;
	} else {
		pc = regs->pc;
		lr = regs->regs[30];
		fp = regs->regs[29];
		sp = regs->sp;
	}
	{
		/* which binary is this: argv[0] */
		unsigned long as = current->mm->arg_start;
		long al = current->mm->arg_end - as;

		if (al > 120)
			al = 120;
		memset(line, 0, 512);
		if (al > 0 && !copy_from_user(line, (void __user *)as, al))
			xa_log("X669ABRT: cmd=%s compat=%d sig=%d\n", line, compat, sig);
	}
	xa_log("X669ABRT: pid=%d tid=%d comm=%s pc=%lx lr=%lx sp=%lx fp=%lx\n",
	       task_tgid_nr(current), task_pid_nr(current), current->comm, pc, lr, sp, fp);
	xa_vma(pc, line, 512);
	xa_log("X669ABRT: pc  %s\n", line);
	xa_vma(lr, line, 512);
	xa_log("X669ABRT: lr  %s\n", line);

	for (i = 0; i < 24 && fp && !(fp & (compat ? 3 : 7)); i++) {
		if (compat) {
			if (copy_from_user(f32, (void __user *)fp, sizeof(f32)))
				break;
			frame[0] = f32[0];
			frame[1] = f32[1];
		} else if (copy_from_user(frame, (void __user *)fp, sizeof(frame)))
			break;
		xa_vma(frame[1], line, 512);
		xa_log("X669ABRT: #%02d %lx %s\n", i, (unsigned long)frame[1], line);
		if (frame[0] <= fp)
			break;
		fp = frame[0];
	}

	/* printable strings on the stack (abort message buffers live here) */
	{
		unsigned long start = sp & ~7UL;
		int got = 0;

		while (got < XA_STACK) {
			int chunk = XA_STACK - got;

			if (copy_from_user(buf + got, (void __user *)(start + got), chunk)) {
				/* try page by page */
				chunk = 256;
				if (copy_from_user(buf + got, (void __user *)(start + got), chunk))
					break;
			}
			got += chunk;
		}
		run = 0;
		for (i = 0; i < got && n < 40; i++) {
			unsigned char c = buf[i];

			if (c >= 0x20 && c < 0x7f) {
				run++;
			} else {
				if (run >= 24) {
					int l = run > 200 ? 200 : run;

					memcpy(line, buf + i - run, l);
					line[l] = 0;
					xa_log("X669ABRT: str %s\n", line);
					n++;
				}
				run = 0;
			}
		}
	}
out:
	kfree(buf);
	kfree(line);
}
