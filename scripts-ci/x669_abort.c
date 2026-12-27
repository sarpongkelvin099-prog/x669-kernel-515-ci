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

#define XA_STACK (24 * 1024)
#define XA_MAX_REPORTS 8

static atomic_t xa_count = ATOMIC_INIT(0);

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

void x669_abort_report(void)
{
	struct pt_regs *regs = task_pt_regs(current);
	char *buf, *line;
	unsigned long fp, sp, pc, lr;
	int i, run, n = 0;
	u64 frame[2];

	if (!regs || !user_mode(regs) || !current->mm)
		return;
	if (!strstr(current->comm, "surfaceflinger") && !strstr(current->comm, "omposer") &&
	    !strstr(current->comm, "allocator") && !strstr(current->comm, "hwc") &&
	    !strstr(current->comm, "RenderEngine") && !strstr(current->comm, "binder"))
		return;
	if (atomic_inc_return(&xa_count) > XA_MAX_REPORTS)
		return;

	buf = kmalloc(XA_STACK, GFP_KERNEL);
	line = kmalloc(512, GFP_KERNEL);
	if (!buf || !line)
		goto out;

	pc = regs->pc;
	lr = regs->regs[30];
	fp = regs->regs[29];
	sp = regs->sp;
	pr_err("X669ABRT: pid=%d tid=%d comm=%s pc=%lx lr=%lx sp=%lx fp=%lx\n",
	       task_tgid_nr(current), task_pid_nr(current), current->comm, pc, lr, sp, fp);
	xa_vma(pc, line, 512);
	pr_err("X669ABRT: pc  %s\n", line);
	xa_vma(lr, line, 512);
	pr_err("X669ABRT: lr  %s\n", line);

	for (i = 0; i < 24 && fp && !(fp & 7); i++) {
		if (copy_from_user(frame, (void __user *)fp, sizeof(frame)))
			break;
		xa_vma(frame[1], line, 512);
		pr_err("X669ABRT: #%02d %lx %s\n", i, (unsigned long)frame[1], line);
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
					pr_err("X669ABRT: str %s\n", line);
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
