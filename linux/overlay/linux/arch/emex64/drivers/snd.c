/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <sound/core.h>
#include <sound/control.h>
#include <sound/hwdep.h>
#include <sound/pcm.h>
#include <asm/emex64.h>
#include <asm/page.h>
#include <asm/setup.h>

#define SB_DEVICE			0x0005

#define SB_FM_ADDR			(0x0 * 8)
#define SB_FM_DATA			(0x1 * 8)
#define SB_FM_ADDR2			(0x2 * 8)
#define SB_FM_DATA2			(0x3 * 8)
#define SB_MIXER_ADDR		(0x4 * 8)
#define SB_MIXER_DATA		(0x5 * 8)
#define SB_RESET			(0x6 * 8)
#define SB_READ_DATA		(0xa * 8)
#define SB_WRITE			(0xc * 8)
#define SB_READ_STATUS		(0xe * 8)
#define SB_ACK16			(0xf * 8)
#define SB_DMA_ADDR			0x100
#define SB_DMA_SIZE			0x108
#define SB_DMA_POS			0x110
#define SB_FM_QUEUE			0x120
#define SB_FM_QUEUED		0x128

#define MIXER_MASTER		0x30
#define MIXER_VOICE			0x32
#define MIXER_FM			0x34
#define MIXER_IRQ_STATUS	0x82
#define IRQ_8				(1 << 0)
#define IRQ_16				(1 << 1)

#define DSP_SPEAKER_ON		0xd1
#define DSP_RATE			0x41
#define DSP_OUT_16			0xb6
#define DSP_OUT_8			0xc6
#define DSP_MODE_SIGNED		0x10
#define DSP_MODE_STEREO		0x20
#define DSP_PAUSE_8			0xd0
#define DSP_CONTINUE_8		0xd4
#define DSP_PAUSE_16		0xd5
#define DSP_CONTINUE_16		0xd6

#define E64SND_FM_NOW		_IOW('H', 0x80, __u32)
#define E64SND_FM_QUEUED	_IOR('H', 0x81, __u64)
#define E64SND_FM_FLUSH		_IO('H', 0x82)

struct e64snd {
	struct snd_card *card;
	struct snd_pcm_substream *substream;
	unsigned long regs;
	unsigned int irq;
	spinlock_t lock;
	bool bits16;
};

static void e64snd_dsp(struct e64snd *chip, u8 v)
{
	emex64_write(chip->regs + SB_WRITE, v);
}

static u8 e64snd_mixer_read(struct e64snd *chip, u8 reg)
{
	unsigned long flags;
	u8 v;

	spin_lock_irqsave(&chip->lock, flags);
	emex64_write(chip->regs + SB_MIXER_ADDR, reg);
	v = emex64_read(chip->regs + SB_MIXER_DATA);
	spin_unlock_irqrestore(&chip->lock, flags);
	return v;
}

static void e64snd_mixer_write(struct e64snd *chip, u8 reg, u8 v)
{
	unsigned long flags;

	spin_lock_irqsave(&chip->lock, flags);
	emex64_write(chip->regs + SB_MIXER_ADDR, reg);
	emex64_write(chip->regs + SB_MIXER_DATA, v);
	spin_unlock_irqrestore(&chip->lock, flags);
}

static void e64snd_fm_now(struct e64snd *chip, unsigned int reg, u8 v)
{
	unsigned long flags;

	spin_lock_irqsave(&chip->lock, flags);
	emex64_write(chip->regs + ((reg & 0x100) ? SB_FM_ADDR2 : SB_FM_ADDR), reg & 0xff);
	emex64_write(chip->regs + ((reg & 0x100) ? SB_FM_DATA2 : SB_FM_DATA), v);
	spin_unlock_irqrestore(&chip->lock, flags);
}

static const struct snd_pcm_hardware e64snd_hw = {
	.info = SNDRV_PCM_INFO_MMAP | SNDRV_PCM_INFO_MMAP_VALID | SNDRV_PCM_INFO_INTERLEAVED | SNDRV_PCM_INFO_BLOCK_TRANSFER | SNDRV_PCM_INFO_PAUSE,
	.formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_U8,
	.rates = SNDRV_PCM_RATE_CONTINUOUS | SNDRV_PCM_RATE_8000_48000,
	.rate_min = 4000,
	.rate_max = 48000,
	.channels_min = 1,
	.channels_max = 2,
	.buffer_bytes_max = 128 * 1024,
	.period_bytes_min = 64,
	.period_bytes_max = 64 * 1024,
	.periods_min = 2,
	.periods_max = 1024,
};

static int e64snd_open(struct snd_pcm_substream *substream)
{
	struct e64snd *chip = snd_pcm_substream_chip(substream);

	substream->runtime->hw = e64snd_hw;
	chip->substream = substream;
	return snd_pcm_hw_constraint_integer(substream->runtime, SNDRV_PCM_HW_PARAM_PERIODS);
}

static int e64snd_close(struct snd_pcm_substream *substream)
{
	struct e64snd *chip = snd_pcm_substream_chip(substream);

	chip->substream = NULL;
	synchronize_irq(chip->irq);
	return 0;
}

static int e64snd_prepare(struct snd_pcm_substream *substream)
{
	struct e64snd *chip = snd_pcm_substream_chip(substream);
	struct snd_pcm_runtime *runtime = substream->runtime;

	chip->bits16 = runtime->format == SNDRV_PCM_FORMAT_S16_LE;
	e64snd_dsp(chip, chip->bits16 ? DSP_PAUSE_16 : DSP_PAUSE_8);
	emex64_write(chip->regs + SB_DMA_ADDR, __pa(runtime->dma_area));
	emex64_write(chip->regs + SB_DMA_SIZE, snd_pcm_lib_buffer_bytes(substream));
	e64snd_dsp(chip, DSP_RATE);
	e64snd_dsp(chip, runtime->rate >> 8);
	e64snd_dsp(chip, runtime->rate);
	return 0;
}

static int e64snd_trigger(struct snd_pcm_substream *substream, int cmd)
{
	struct e64snd *chip = snd_pcm_substream_chip(substream);
	struct snd_pcm_runtime *runtime = substream->runtime;
	unsigned int samples;

	switch(cmd)
	{
		case SNDRV_PCM_TRIGGER_START:
			samples = snd_pcm_lib_period_bytes(substream) / (chip->bits16 ? 2 : 1) - 1;
			e64snd_dsp(chip, chip->bits16 ? DSP_OUT_16 : DSP_OUT_8);
			e64snd_dsp(chip, (chip->bits16 ? DSP_MODE_SIGNED : 0) | (runtime->channels == 2 ? DSP_MODE_STEREO : 0));
			e64snd_dsp(chip, samples);
			e64snd_dsp(chip, samples >> 8);
			return 0;
		case SNDRV_PCM_TRIGGER_STOP:
		case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
			e64snd_dsp(chip, chip->bits16 ? DSP_PAUSE_16 : DSP_PAUSE_8);
			return 0;
		case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
			e64snd_dsp(chip, chip->bits16 ? DSP_CONTINUE_16 : DSP_CONTINUE_8);
			return 0;
		default:
			return -EINVAL;
	}
}

static snd_pcm_uframes_t e64snd_pointer(struct snd_pcm_substream *substream)
{
	struct e64snd *chip = snd_pcm_substream_chip(substream);
	struct snd_pcm_runtime *runtime = substream->runtime;
	snd_pcm_uframes_t at = bytes_to_frames(runtime, emex64_read(chip->regs + SB_DMA_POS));

	return at < runtime->buffer_size ? at : 0;
}

static const struct snd_pcm_ops e64snd_pcm_ops = {
	.open = e64snd_open,
	.close = e64snd_close,
	.prepare = e64snd_prepare,
	.trigger = e64snd_trigger,
	.pointer = e64snd_pointer,
};

static irqreturn_t e64snd_interrupt(int irq, void *data)
{
	struct e64snd *chip = data;
	struct snd_pcm_substream *substream;
	u8 status = e64snd_mixer_read(chip, MIXER_IRQ_STATUS);

	if(status & IRQ_16)
	{
		emex64_read(chip->regs + SB_ACK16);
	}
	if(status & IRQ_8)
	{
		emex64_read(chip->regs + SB_READ_STATUS);
	}

	substream = READ_ONCE(chip->substream);
	if((status & (IRQ_8 | IRQ_16)) && substream)
	{
		snd_pcm_period_elapsed(substream);
	}
	return IRQ_HANDLED;
}

static int e64snd_volume_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 2;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = 31;
	return 0;
}

static int e64snd_volume_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	struct e64snd *chip = snd_kcontrol_chip(kcontrol);
	u8 reg = kcontrol->private_value;

	ucontrol->value.integer.value[0] = e64snd_mixer_read(chip, reg) >> 3;
	ucontrol->value.integer.value[1] = e64snd_mixer_read(chip, reg + 1) >> 3;
	return 0;
}

static int e64snd_volume_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	struct e64snd *chip = snd_kcontrol_chip(kcontrol);
	u8 reg = kcontrol->private_value;
	u8 left = (ucontrol->value.integer.value[0] & 31) << 3;
	u8 right = (ucontrol->value.integer.value[1] & 31) << 3;
	int changed = left != (e64snd_mixer_read(chip, reg) & 0xf8) || right != (e64snd_mixer_read(chip, reg + 1) & 0xf8);

	e64snd_mixer_write(chip, reg, left);
	e64snd_mixer_write(chip, reg + 1, right);
	return changed;
}

#define E64SND_VOLUME(xname, reg) \
{ \
	.iface = SNDRV_CTL_ELEM_IFACE_MIXER, \
	.name = xname, \
	.info = e64snd_volume_info, \
	.get = e64snd_volume_get, \
	.put = e64snd_volume_put, \
	.private_value = reg, \
}

static const struct snd_kcontrol_new e64snd_controls[] = {
	E64SND_VOLUME("Master Playback Volume", MIXER_MASTER),
	E64SND_VOLUME("PCM Playback Volume", MIXER_VOICE),
	E64SND_VOLUME("Synth Playback Volume", MIXER_FM),
};

static long e64snd_fm_write(struct snd_hwdep *hw, const char __user *buf, long count, loff_t *offset)
{
	struct e64snd *chip = hw->private_data;
	long done = 0;
	u64 entry;

	while(count - done >= (long)sizeof(entry))
	{
		if(copy_from_user(&entry, buf + done, sizeof(entry)))
		{
			return done ? done : -EFAULT;
		}
		emex64_write(chip->regs + SB_FM_QUEUE, entry);
		done += sizeof(entry);
	}

	return done ? done : -EINVAL;
}

static int e64snd_fm_ioctl(struct snd_hwdep *hw, struct file *file, unsigned int cmd, unsigned long arg)
{
	struct e64snd *chip = hw->private_data;
	u64 queued;
	u32 now;

	switch(cmd)
	{
		case E64SND_FM_NOW:
			if(get_user(now, (u32 __user *)arg))
			{
				return -EFAULT;
			}
			e64snd_fm_now(chip, (now >> 8) & 0x1ff, now);
			return 0;
		case E64SND_FM_QUEUED:
			queued = emex64_read(chip->regs + SB_FM_QUEUED);
			return put_user(queued, (u64 __user *)arg) ? -EFAULT : 0;
		case E64SND_FM_FLUSH:
			emex64_write(chip->regs + SB_FM_QUEUED, 0);
			return 0;
		default:
			return -ENOTTY;
	}
}

static int e64snd_fm_release(struct snd_hwdep *hw, struct file *file)
{
	struct e64snd *chip = hw->private_data;
	unsigned int i;

	emex64_write(chip->regs + SB_FM_QUEUED, 0);
	for(i = 0; i < 9; i++)
	{
		e64snd_fm_now(chip, 0xb0 + i, 0);
		e64snd_fm_now(chip, 0x1b0 + i, 0);
	}
	e64snd_fm_now(chip, 0xbd, 0);
	return 0;
}

static int __init e64snd_init(void)
{
	struct platform_device *pdev;
	struct snd_card *card;
	struct snd_hwdep *hw;
	struct snd_pcm *pcm;
	struct e64snd *chip;
	unsigned long cfg, bar;
	unsigned int irq, i;
	int ret;

	cfg = emex64_pci_find(EMEX64_PCI_VENDOR, SB_DEVICE, &bar, &irq);
	if(!cfg || !bar)
	{
		return -ENODEV;
	}
	emex64_pci_enable(cfg, EMEX64_PCI_MEM | EMEX64_PCI_MASTER | EMEX64_PCI_IRQ);

	emex64_write(bar + SB_RESET, 1);
	emex64_write(bar + SB_RESET, 0);
	if(!(emex64_read(bar + SB_READ_STATUS) & 0x80) || emex64_read(bar + SB_READ_DATA) != 0xaa)
	{
		return -ENODEV;
	}

	pdev = platform_device_register_simple("emex64-sound", -1, NULL, 0);
	if(IS_ERR(pdev))
	{
		return PTR_ERR(pdev);
	}

	ret = snd_card_new(&pdev->dev, -1, "emex64", THIS_MODULE, sizeof(*chip), &card);
	if(ret)
	{
		goto no_card;
	}

	chip = card->private_data;
	chip->card = card;
	chip->regs = bar;
	chip->irq = irq;
	spin_lock_init(&chip->lock);

	strscpy(card->driver, "emex64-sb16", sizeof(card->driver));
	strscpy(card->shortname, "emex64 Sound Blaster 16", sizeof(card->shortname));
	snprintf(card->longname, sizeof(card->longname), "emex64 Sound Blaster 16, irq %u", irq);
	strscpy(card->mixername, "CT1745", sizeof(card->mixername));

	ret = snd_pcm_new(card, "SB16", 0, 1, 0, &pcm);
	if(ret)
	{
		goto free_card;
	}
	pcm->private_data = chip;
	strscpy(pcm->name, "Sound Blaster 16", sizeof(pcm->name));
	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &e64snd_pcm_ops);
	snd_pcm_set_managed_buffer_all(pcm, SNDRV_DMA_TYPE_CONTINUOUS, NULL, 64 * 1024, 128 * 1024);

	for(i = 0; i < ARRAY_SIZE(e64snd_controls); i++)
	{
		ret = snd_ctl_add(card, snd_ctl_new1(&e64snd_controls[i], chip));
		if(ret)
		{
			goto free_card;
		}
	}

	ret = snd_hwdep_new(card, "OPL3", 0, &hw);
	if(ret)
	{
		goto free_card;
	}
	hw->private_data = chip;
	hw->iface = SNDRV_HWDEP_IFACE_OPL3;
	hw->exclusive = 1;
	hw->ops.write = e64snd_fm_write;
	hw->ops.ioctl = e64snd_fm_ioctl;
	hw->ops.release = e64snd_fm_release;
	strscpy(hw->name, "OPL3 FM", sizeof(hw->name));

	ret = request_irq(irq, e64snd_interrupt, 0, "emex64-sound", chip);
	if(ret)
	{
		goto free_card;
	}

	e64snd_dsp(chip, DSP_SPEAKER_ON);

	ret = snd_card_register(card);
	if(ret)
	{
		free_irq(irq, chip);
		goto free_card;
	}

	dev_info(card->dev, "emex64 Sound Blaster 16, irq %u\n", irq);
	return 0;

free_card:
	snd_card_free(card);
no_card:
	platform_device_unregister(pdev);
	return ret;
}

device_initcall(e64snd_init);
