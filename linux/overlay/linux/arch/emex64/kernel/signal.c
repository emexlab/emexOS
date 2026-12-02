/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/entry-common.h>
#include <linux/resume_user_mode.h>
#include <linux/sched/signal.h>
#include <linux/signal.h>
#include <linux/syscalls.h>
#include <linux/uaccess.h>
#include <asm/ucontext.h>

void emex64_fpu_save(struct thread_struct *t);
void emex64_fpu_restore(struct thread_struct *t);

struct rt_sigframe {
	struct siginfo info;
	struct ucontext uc;
};

struct call_frame {
	unsigned long free;
	unsigned long fp;
	unsigned long ra;
};

static void regs_to_user(struct user_regs_struct *u, const struct pt_regs *r)
{
	memcpy(u->r, r->r, sizeof(u->r));
	u->rr = r->rr;
	memcpy(u->er, r->er, sizeof(u->er));
	u->sp = r->sp;
	u->fp = r->fp;
	u->cf = r->cf;
	u->pc = r->epc;
}

static long setup_sigcontext(struct sigcontext __user *sc, struct pt_regs *regs)
{
	struct user_regs_struct u;
	long err = 0;

	regs_to_user(&u, regs);
	err |= __copy_to_user(&sc->sc_regs, &u, sizeof(u));
	emex64_fpu_save(&current->thread);
	err |= __copy_to_user(sc->sc_fpregs.fr, current->thread.fregs, sizeof(current->thread.fregs));
	err |= __put_user(current->thread.fpc, &sc->sc_fpregs.fpc);
	return err;
}

static long restore_sigcontext(struct pt_regs *regs, struct sigcontext __user *sc)
{
	struct user_regs_struct u;
	long err = 0;

	err |= __copy_from_user(&u, &sc->sc_regs, sizeof(u));
	err |= __copy_from_user(current->thread.fregs, sc->sc_fpregs.fr, sizeof(current->thread.fregs));
	err |= __get_user(current->thread.fpc, &sc->sc_fpregs.fpc);
	if(err)
	{
		return err;
	}
	emex64_regs_auth(regs);
	memcpy(regs->r, u.r, sizeof(regs->r));
	regs->rr = u.rr;
	memcpy(regs->er, u.er, sizeof(regs->er));
	regs->sp = u.sp;
	regs->fp = u.fp;
	regs->cf = u.cf;
	regs->epc = u.pc;
	regs->orig_rr = -1;
	emex64_regs_sign(regs);
	emex64_fpu_restore(&current->thread);
	return 0;
}

SYSCALL_DEFINE0(rt_sigreturn)
{
	struct pt_regs *regs = current_pt_regs();
	struct rt_sigframe __user *frame;
	sigset_t set;

	current->restart_block.fn = do_no_restart_syscall;

	frame = (struct rt_sigframe __user *)(regs->sp + 8);
	if(!access_ok(frame, sizeof(*frame)))
	{
		goto badframe;
	}
	if(__copy_from_user(&set, &frame->uc.uc_sigmask, sizeof(set)))
	{
		goto badframe;
	}
	set_current_blocked(&set);
	if(restore_sigcontext(regs, &frame->uc.uc_mcontext))
	{
		goto badframe;
	}
	if(restore_altstack(&frame->uc.uc_stack))
	{
		goto badframe;
	}
	return regs->rr;

badframe:
	force_sig(SIGSEGV);
	return 0;
}

static int setup_rt_frame(struct ksignal *ksig, sigset_t *set, struct pt_regs *regs)
{
	struct rt_sigframe __user *frame;
	struct call_frame __user *call;
	unsigned long sp;
	long err = 0;

	if(!(ksig->ka.sa.sa_flags & SA_RESTORER))
	{
		return -EFAULT;
	}

	sp = sigsp(regs->sp, ksig);
	sp = (sp - sizeof(struct rt_sigframe)) & ~15UL;
	frame = (struct rt_sigframe __user *)sp;
	call = (struct call_frame __user *)(sp - sizeof(*call));
	if(!access_ok(call, sizeof(*call) + sizeof(*frame)))
	{
		return -EFAULT;
	}

	err |= copy_siginfo_to_user(&frame->info, &ksig->info);
	err |= __put_user(0, &frame->uc.uc_flags);
	err |= __put_user(NULL, &frame->uc.uc_link);
	err |= __save_altstack(&frame->uc.uc_stack, regs->sp);
	err |= setup_sigcontext(&frame->uc.uc_mcontext, regs);
	err |= __copy_to_user(&frame->uc.uc_sigmask, set, sizeof(*set));
	err |= __put_user(regs->fp, &call->fp);
	err |= __put_user((unsigned long)ksig->ka.sa.sa_restorer, &call->ra);
	if(err)
	{
		return -EFAULT;
	}

	emex64_regs_auth(regs);
	regs->sp = (unsigned long)call;
	regs->fp = (unsigned long)call;
	regs->epc = (unsigned long)ksig->ka.sa.sa_handler;
	emex64_regs_sign(regs);
	regs->r[0] = ksig->sig;
	regs->r[1] = (unsigned long)&frame->info;
	regs->r[2] = (unsigned long)&frame->uc;
	return 0;
}

static void handle_signal(struct ksignal *ksig, struct pt_regs *regs)
{
	sigset_t *oldset = sigmask_to_save();
	int ret;

	if(in_syscall(regs))
	{
		switch(regs->rr)
		{
			case -ERESTART_RESTARTBLOCK:
			case -ERESTARTNOHAND:
				regs->rr = -EINTR;
				break;
			case -ERESTARTSYS:
				if(!(ksig->ka.sa.sa_flags & SA_RESTART))
				{
					regs->rr = -EINTR;
					break;
				}
				fallthrough;
			case -ERESTARTNOINTR:
				regs->rr = regs->orig_rr;
				emex64_regs_auth(regs);
				regs->epc -= 1;
				emex64_regs_sign(regs);
				break;
		}
		regs->orig_rr = -1;
	}

	ret = setup_rt_frame(ksig, oldset, regs);
	signal_setup_done(ret, ksig, 0);
}

void arch_do_signal_or_restart(struct pt_regs *regs)
{
	struct ksignal ksig;

	if(get_signal(&ksig))
	{
		handle_signal(&ksig, regs);
		return;
	}

	if(in_syscall(regs))
	{
		switch(regs->rr)
		{
			case -ERESTARTNOHAND:
			case -ERESTARTSYS:
			case -ERESTARTNOINTR:
				regs->rr = regs->orig_rr;
				emex64_regs_auth(regs);
				regs->epc -= 1;
				emex64_regs_sign(regs);
				break;
			case -ERESTART_RESTARTBLOCK:
				regs->rr = __NR_restart_syscall;
				emex64_regs_auth(regs);
				regs->epc -= 1;
				emex64_regs_sign(regs);
				break;
		}
		regs->orig_rr = -1;
	}

	restore_saved_sigmask();
}
