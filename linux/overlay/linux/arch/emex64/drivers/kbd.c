/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/init.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <asm/emex64.h>

#define KBD_DATA		0x00
#define KBD_STATUS		0x08
#define KBD_CMD			0x08
#define KBD_OBF			(1 << 0)
#define KBD_MOUSE_OBF	(1 << 5)
#define KBD_MOUSE_ON	0xa8

static struct input_dev *kbd_dev;
static bool kbd_e0;

static const unsigned short kbd_e0_keys[128] = {
	[0x1c] = KEY_KPENTER,
	[0x1d] = KEY_RIGHTCTRL,
	[0x35] = KEY_KPSLASH,
	[0x37] = KEY_SYSRQ,
	[0x38] = KEY_RIGHTALT,
	[0x47] = KEY_HOME,
	[0x48] = KEY_UP,
	[0x49] = KEY_PAGEUP,
	[0x4b] = KEY_LEFT,
	[0x4d] = KEY_RIGHT,
	[0x4f] = KEY_END,
	[0x50] = KEY_DOWN,
	[0x51] = KEY_PAGEDOWN,
	[0x52] = KEY_INSERT,
	[0x53] = KEY_DELETE,
	[0x5b] = KEY_LEFTMETA,
	[0x5c] = KEY_RIGHTMETA,
	[0x5d] = KEY_COMPOSE,
};

static void kbd_byte(u8 b)
{
	unsigned int code = b & 0x7f, key;
	bool down = !(b & 0x80);

	if(b == 0xe0)
	{
		kbd_e0 = true;
		return;
	}

	if(kbd_e0)
	{
		kbd_e0 = false;
		key = kbd_e0_keys[code];
	}
	else
	{
		key = code <= 0x58 ? code : 0;
	}

	if(!key)
	{
		return;
	}

	if(down && test_bit(key, kbd_dev->key))
	{
		input_event(kbd_dev, EV_KEY, key, 2);
	}
	else
	{
		input_report_key(kbd_dev, key, down);
	}
	input_sync(kbd_dev);
}

#ifdef CONFIG_EMEX64_MOUSE
static struct input_dev *mouse_dev;
static u8 mouse_packet[3];
static unsigned int mouse_count;

static void mouse_byte(u8 b)
{
	if(!mouse_dev || (!mouse_count && !(b & 0x08)))
	{
		return;
	}

	mouse_packet[mouse_count++] = b;
	if(mouse_count < 3)
	{
		return;
	}
	mouse_count = 0;

	input_report_key(mouse_dev, BTN_LEFT, mouse_packet[0] & 0x01);
	input_report_key(mouse_dev, BTN_RIGHT, mouse_packet[0] & 0x02);
	input_report_key(mouse_dev, BTN_MIDDLE, mouse_packet[0] & 0x04);
	input_report_rel(mouse_dev, REL_X, (s8)mouse_packet[1]);
	input_report_rel(mouse_dev, REL_Y, (s8)mouse_packet[2]);
	input_sync(mouse_dev);
}

static void __init mouse_init(void)
{
	struct input_dev *dev = input_allocate_device();

	if(!dev)
	{
		return;
	}

	dev->name = "PS/2 mouse";
	dev->phys = "emex64-8042/input1";
	dev->id.bustype = BUS_I8042;
	__set_bit(EV_KEY, dev->evbit);
	__set_bit(EV_REL, dev->evbit);
	__set_bit(BTN_LEFT, dev->keybit);
	__set_bit(BTN_RIGHT, dev->keybit);
	__set_bit(BTN_MIDDLE, dev->keybit);
	__set_bit(REL_X, dev->relbit);
	__set_bit(REL_Y, dev->relbit);

	if(input_register_device(dev))
	{
		input_free_device(dev);
		return;
	}

	mouse_dev = dev;
	emex64_write(EMEX64_KBD + KBD_CMD, KBD_MOUSE_ON);
}
#else
static inline void mouse_byte(u8 b)
{
}

static inline void mouse_init(void)
{
}
#endif

static irqreturn_t kbd_interrupt(int irq, void *dev)
{
	unsigned long status;

	while((status = emex64_read(EMEX64_KBD + KBD_STATUS)) & KBD_OBF)
	{
		u8 b = emex64_read(EMEX64_KBD + KBD_DATA);

		if(!(status & KBD_MOUSE_OBF))
		{
			kbd_byte(b);
		}
		else
		{
			mouse_byte(b);
		}
	}

	return IRQ_HANDLED;
}

static int __init emex64_kbd_init(void)
{
	unsigned int i;
	int ret;

	kbd_dev = input_allocate_device();
	if(!kbd_dev)
	{
		return -ENOMEM;
	}

	kbd_dev->name = "PS/2 keyboard";
	kbd_dev->phys = "emex64-8042/input0";
	kbd_dev->id.bustype = BUS_I8042;
	__set_bit(EV_KEY, kbd_dev->evbit);
	__set_bit(EV_REP, kbd_dev->evbit);
	kbd_dev->rep[REP_DELAY] = 250;
	kbd_dev->rep[REP_PERIOD] = 33;

	for(i = 1; i <= 0x58; i++)
	{
		__set_bit(i, kbd_dev->keybit);
	}
	for(i = 0; i < ARRAY_SIZE(kbd_e0_keys); i++)
	{
		if(kbd_e0_keys[i])
		{
			__set_bit(kbd_e0_keys[i], kbd_dev->keybit);
		}
	}

	ret = input_register_device(kbd_dev);
	if(ret)
	{
		input_free_device(kbd_dev);
		return ret;
	}

	mouse_init();

	emex64_write(EMEX64_KBD + KBD_CMD, 0xae);
	while(emex64_read(EMEX64_KBD + KBD_STATUS) & KBD_OBF)
	{
		emex64_read(EMEX64_KBD + KBD_DATA);
	}

	ret = request_irq(EMEX64_IRQ_KBD, kbd_interrupt, 0, "keyboard", kbd_dev);
	if(ret)
	{
		input_unregister_device(kbd_dev);
		return ret;
	}

	enable_irq_wake(EMEX64_IRQ_KBD);
	return 0;
}

device_initcall(emex64_kbd_init);
