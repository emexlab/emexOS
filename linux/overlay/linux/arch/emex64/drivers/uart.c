/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/console.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/serial.h>
#include <linux/serial_core.h>
#include <linux/tty.h>
#include <linux/tty_flip.h>
#include <asm/emex64.h>
#include <asm/setup.h>

#define UART_DATA			0x00
#define UART_STATUS			0x08
#define UART_CONTROL		0x10

#define UART_RX_READY		(1 << 0)
#define UART_TX_EMPTY		(1 << 1)
#define UART_OVERFLOW		(1 << 3)
#define UART_CTRL_RX_IRQ	(1 << 0)
#define UART_CTRL_RESET		(1 << 2)

#define PORT_EMEX64			124

static struct uart_port emex64_port;

static unsigned long ureg(struct uart_port *port, unsigned int reg)
{
	return emex64_read(port->mapbase + reg);
}

static void uwrite(struct uart_port *port, unsigned int reg, unsigned long v)
{
	emex64_write(port->mapbase + reg, v);
}

static void emex64_uart_putc(struct uart_port *port, unsigned char c)
{
	while(!(ureg(port, UART_STATUS) & UART_TX_EMPTY))
	{
		cpu_relax();
	}
	uwrite(port, UART_DATA, c);
}

static unsigned int emex64_tx_empty(struct uart_port *port)
{
	return ureg(port, UART_STATUS) & UART_TX_EMPTY ? TIOCSER_TEMT : 0;
}

static void emex64_set_mctrl(struct uart_port *port, unsigned int mctrl)
{
}

static unsigned int emex64_get_mctrl(struct uart_port *port)
{
	return TIOCM_CAR | TIOCM_DSR | TIOCM_CTS;
}

static void emex64_stop_tx(struct uart_port *port)
{
}

static void emex64_start_tx(struct uart_port *port)
{
	u8 ch;
	uart_port_tx(port, ch, true, emex64_uart_putc(port, ch));
}

static void emex64_stop_rx(struct uart_port *port)
{
	uwrite(port, UART_CONTROL, 0);
}

static void emex64_receive(struct uart_port *port)
{
	struct tty_port *tport = &port->state->port;
	unsigned long status;

	while((status = ureg(port, UART_STATUS)) & UART_RX_READY)
	{
		unsigned char ch = ureg(port, UART_DATA);

		port->icount.rx++;
		if(status & UART_OVERFLOW)
		{
			port->icount.overrun++;
		}
		if(uart_handle_sysrq_char(port, ch))
		{
			continue;
		}
		tty_insert_flip_char(tport, ch, TTY_NORMAL);
	}

	tty_flip_buffer_push(tport);
}

static irqreturn_t emex64_uart_irq(int irq, void *dev)
{
	struct uart_port *port = dev;

	uart_port_lock(port);
	emex64_receive(port);
	uart_port_unlock(port);

	return IRQ_HANDLED;
}

static int emex64_startup(struct uart_port *port)
{
	int ret;

	ret = request_irq(port->irq, emex64_uart_irq, 0, "ttyS", port);
	if(ret)
	{
		return ret;
	}

	enable_irq_wake(port->irq);

	uwrite(port, UART_CONTROL, UART_CTRL_RX_IRQ);
	uart_port_lock_irq(port);
	emex64_receive(port);
	uart_port_unlock_irq(port);

	return 0;
}

static void emex64_shutdown(struct uart_port *port)
{
	uwrite(port, UART_CONTROL, 0);
	disable_irq_wake(port->irq);
	free_irq(port->irq, port);
}

static void emex64_set_termios(struct uart_port *port, struct ktermios *new, const struct ktermios *old)
{
	unsigned long flags;
	new->c_cflag &= ~(CSIZE | CSTOPB | PARENB | CRTSCTS);
	new->c_cflag |= CS8 | CLOCAL;
	uart_port_lock_irqsave(port, &flags);
	uart_update_timeout(port, new->c_cflag, 115200);
	uart_port_unlock_irqrestore(port, flags);
	tty_termios_encode_baud_rate(new, 115200, 115200);
}

static const char *emex64_type(struct uart_port *port)
{
	return port->type == PORT_EMEX64 ? "emex64-uart" : NULL;
}

static void emex64_release_port(struct uart_port *port)
{
}

static int emex64_request_port(struct uart_port *port)
{
	return 0;
}

static void emex64_config_port(struct uart_port *port, int flags)
{
	if(flags & UART_CONFIG_TYPE)
	{
		port->type = PORT_EMEX64;
	}
}

static int emex64_verify_port(struct uart_port *port, struct serial_struct *ser)
{
	return ser->type != PORT_UNKNOWN && ser->type != PORT_EMEX64 ? -EINVAL : 0;
}

static const struct uart_ops emex64_uart_ops = {
	.tx_empty		= emex64_tx_empty,
	.set_mctrl		= emex64_set_mctrl,
	.get_mctrl		= emex64_get_mctrl,
	.stop_tx		= emex64_stop_tx,
	.start_tx		= emex64_start_tx,
	.stop_rx		= emex64_stop_rx,
	.startup		= emex64_startup,
	.shutdown		= emex64_shutdown,
	.set_termios	= emex64_set_termios,
	.type			= emex64_type,
	.release_port	= emex64_release_port,
	.request_port	= emex64_request_port,
	.config_port	= emex64_config_port,
	.verify_port	= emex64_verify_port,
};

static void emex64_console_putchar(struct uart_port *port, unsigned char ch)
{
	emex64_uart_putc(port, ch);
}

static void emex64_console_write(struct console *co, const char *s, unsigned int count)
{
	struct uart_port *port = &emex64_port;
	unsigned long flags;
	int locked = 1;

	if(oops_in_progress)
	{
		locked = uart_port_trylock_irqsave(port, &flags);
	}
	else
	{
		uart_port_lock_irqsave(port, &flags);
	}

	uart_console_write(port, s, count, emex64_console_putchar);
	if(locked)
	{
		uart_port_unlock_irqrestore(port, flags);
	}
}

static int emex64_console_setup(struct console *co, char *options)
{
	return co->index == 0 ? 0 : -ENODEV;
}

static struct uart_driver emex64_uart_driver;

static struct console emex64_console = {
	.name		= "ttyS",
	.write		= emex64_console_write,
	.device		= uart_console_device,
	.setup		= emex64_console_setup,
	.flags		= CON_PRINTBUFFER,
	.index		= -1,
	.data		= &emex64_uart_driver,
};

static struct uart_driver emex64_uart_driver = {
	.owner			= THIS_MODULE,
	.driver_name	= "emex64-uart",
	.dev_name		= "ttyS",
	.major			= TTY_MAJOR,
	.minor			= 64,
	.nr				= 1,
	.cons			= &emex64_console,
};

static void emex64_port_init(void)
{
	struct uart_port *port = &emex64_port;
	if(port->ops)
	{
		return;
	}

	port->mapbase	= EMEX64_PHYS(EMEX64_UART);
	port->membase	= (void __iomem *)EMEX64_UART;
	port->iotype	= UPIO_MEM;
	port->irq		= EMEX64_IRQ_UART;
	port->uartclk	= 115200 * 16;
	port->fifosize	= 1;
	port->ops		= &emex64_uart_ops;
	port->flags		= UPF_BOOT_AUTOCONF;
	port->type		= PORT_EMEX64;
	port->line		= 0;

	spin_lock_init(&port->lock);
}

static int __init emex64_console_init(void)
{
	emex64_port_init();

	if(emex64_display)
	{
		return 0;
	}

	if(emex64_boot_console_used)
	{
		emex64_console.flags &= ~CON_PRINTBUFFER;
	}

	register_console(&emex64_console);

	return 0;
}
console_initcall(emex64_console_init);

static int __init emex64_uart_init(void)
{
	struct platform_device *pdev;
	int ret;

	emex64_port_init();
	pdev = platform_device_register_simple("emex64-uart", -1, NULL, 0);
	if(IS_ERR(pdev))
	{
		return PTR_ERR(pdev);
	}

	emex64_port.dev = &pdev->dev;
	ret = uart_register_driver(&emex64_uart_driver);
	if(ret)
	{
		goto unregister_pdev;
	}

	ret = uart_add_one_port(&emex64_uart_driver, &emex64_port);
	if(ret)
	{
		goto unregister_driver;
	}

	return 0;

unregister_driver:
	uart_unregister_driver(&emex64_uart_driver);
unregister_pdev:
	platform_device_unregister(pdev);
	return ret;
}

device_initcall(emex64_uart_init);
