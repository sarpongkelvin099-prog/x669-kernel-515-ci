// SPDX-License-Identifier: GPL-2.0
/* X669 bring-up: report where a SIGABRT of a graphics process came from.
 * Prints a frame-pointer backtrace (file+offset) and printable strings found
 * on the user stack (bionic's abort message buffer usually lives there). */
#include <linux/sched.h>
#include <linux/sched/mm.h>
#include <linux/sched/signal.h>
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

#define XA_BUFSZ (512 * 1024)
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

static void xa_vma_mm(struct mm_struct *mm, unsigned long addr, char *out, int len)
{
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

static void xa_vma(unsigned long addr, char *out, int len)
{
	xa_vma_mm(current->mm, addr, out, len);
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

/* ---- proof dump: what is system_server doing / waiting for? ---- */
#include <linux/kthread.h>
#include <linux/delay.h>
#include <linux/stacktrace.h>
#include <linux/vmalloc.h>

extern void x669_binder_dump(void);

static noinline void xd_thread(struct task_struct *t, struct mm_struct *mm, int full)
{
	unsigned long ents[8];
	char l[380], a[96], b[96], c[96];
	struct pt_regs *r;
	unsigned long pc, fp, lr, sp;
	int n, i, k, idle = 0;
	u64 fr[2];
	int len;

	n = stack_trace_save_tsk(t, ents, ARRAY_SIZE(ents), 0);
	len = scnprintf(l, sizeof(l), "XD tid=%d %s st=%c k:", t->pid, t->comm,
			task_state_to_char(t));
	for (i = 0; i < n && len < 300; i++) {
		char sym[64];

		snprintf(sym, sizeof(sym), "%pS", (void *)ents[i]);
		if (strstr(sym, "binder_thread_read"))
			idle = 1;
		len += scnprintf(l + len, sizeof(l) - len, " %s", sym);
	}
	if (idle && !full) {
		xa_log("XD tid=%d %s binder-idle\n", t->pid, t->comm);
		return;
	}
	xa_log("%s\n", l);
	if (!mm)
		return;
	r = task_pt_regs(t);
	pc = r->pc;
	if (compat_user_mode(r)) {
		lr = r->regs[14]; fp = r->regs[11]; sp = r->regs[13];
	} else {
		lr = r->regs[30]; fp = r->regs[29]; sp = r->sp;
	}
	xa_vma_mm(mm, pc, a, sizeof(a));
	xa_vma_mm(mm, lr, b, sizeof(b));
	len = scnprintf(l, sizeof(l), "XD   u: pc=%s lr=%s sp=%lx |", a, b, sp);
	for (k = 0; k < 7 && fp && !(fp & 7) && len < 330; k++) {
		if (access_process_vm(t, fp, fr, sizeof(fr), FOLL_FORCE) != sizeof(fr))
			break;
		xa_vma_mm(mm, fr[1], c, sizeof(c));
		len += scnprintf(l + len, sizeof(l) - len, " %s", c);
		if (fr[0] <= fp)
			break;
		fp = fr[0];
	}
	xa_log("%s\n", l);
}

static void xd_proc(const char *name, int full)
{
	static struct task_struct *th[160];
	struct task_struct *p, *t;
	struct task_struct *leader = NULL;
	int n = 0, i;
	struct mm_struct *mm;

	rcu_read_lock();
	for_each_process(p) {
		if (!strcmp(p->comm, name) && p->mm) {
			leader = p;
			get_task_struct(p);
			break;
		}
	}
	if (leader) {
		for_each_thread(leader, t) {
			if (n >= ARRAY_SIZE(th))
				break;
			get_task_struct(t);
			th[n++] = t;
		}
	}
	rcu_read_unlock();
	if (!leader)
		return;
	mm = get_task_mm(leader);
	xa_log("XD ==== %s pid=%d threads=%d up=%llu\n", name, leader->pid, n,
	       (unsigned long long)ktime_get_boottime_seconds());
	for (i = 0; i < n; i++) {
		xd_thread(th[i], mm, full);
		put_task_struct(th[i]);
	}
	if (mm)
		mmput(mm);
	put_task_struct(leader);
}

static void xd_ps(void)
{
	struct task_struct *p;

	rcu_read_lock();
	for_each_process(p)
		xa_log("XP %d %s %c\n", p->pid, p->comm, task_state_to_char(p));
	rcu_read_unlock();
}

#include <linux/umh.h>
#include <drm/drm_print.h>
/* run logcat/getprop/dumpsys from userspace and park the result in
 * init_boot_b MiB 4 (blocks 1024..1279, unused by the kernel loggers) */
static void xd_logcat(void)
{
	static char *argv[] = { "/system/bin/sh", "-c",
		"{ echo '===PROPS'; getprop | grep -E 'sys\\.|init\\.svc\\.|dev\\.|service\\.|ro\\.boottime\\.'; "
		"echo '===WINDOW'; timeout 10 dumpsys window | grep -iE 'bootanim|mSystemBooted|mDisplayEnabled|keyguard|mDrawState|mBootAnimationStopped' | head -40; "
		"echo '===LOGCAT'; logcat -b all -d -v threadtime '*:W' SurfaceFlinger:I HWComposer:I BootAnimation:I ActivityManager:I WindowManager:I SystemServer:I | "
		"grep -aiE 'surfaceflinger|hwcomposer|composer|drm|gralloc|display|bootanim|vsync|HWC|sprd|WindowManager|ActivityManager|FATAL|SystemServer|Watchdog|crtc|atomic' | head -500; } 2>&1 | "
		"while IFS= read -r l; do echo \"LC: $l\" > /dev/kmsg; done",
		NULL };
	static char *envp[] = { "HOME=/", "ANDROID_ROOT=/system",
		"ANDROID_DATA=/data",
		"PATH=/system/bin:/system/xbin:/vendor/bin:/apex/com.android.runtime/bin",
		NULL };
	int r;

	xa_log("XD logcat helper start\n");
	r = call_usermodehelper(argv[0], argv, envp, UMH_WAIT_PROC);
	xa_log("XD logcat helper ret=%d\n", r);
}

static int xd_main(void *arg)
{
	static const int when[] = { 100, 125, 230 };
	int i;

	while (ktime_get_boottime_seconds() < 100)
		msleep(500);
	__drm_debug = 0;

	for (i = 0; i < ARRAY_SIZE(when); i++) {
		while (ktime_get_boottime_seconds() < when[i])
			msleep(1000);
		xa_log("XD ######## dump %d at up=%llu\n", i,
		       (unsigned long long)ktime_get_boottime_seconds());
		if (!i)
			xd_ps();
		x669_binder_dump();
		xd_proc("system_server", i == 0);
		xd_proc("audio.service", 0);
		xd_proc("audioserver", 0);
	}
	xd_logcat();
	return 0;
}

static int __init x669_dump_init(void)
{
	kthread_run(xd_main, NULL, "x669dump");
	return 0;
}
late_initcall(x669_dump_init);
