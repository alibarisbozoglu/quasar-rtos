/* Ibex demo system UART (third_party/ibex-demo-system/rtl/system/uart.sv), polled.
 * RX at +0, TX at +4, status at +8; 128-byte FIFOs; baud rate fixed in the RTL, so there is nothing to set up. */
#define DT_DRV_COMPAT lowrisc_ibex_demo_uart

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/arch/cpu.h>

#define UART_RX       0x0
#define UART_TX       0x4
#define UART_STATUS   0x8
#define STATUS_RX_EMPTY BIT(0)
#define STATUS_TX_FULL  BIT(1)

struct uart_ibex_demo_config {
	mem_addr_t base;
};

static int uart_ibex_demo_poll_in(const struct device *dev, unsigned char *c)
{
	const struct uart_ibex_demo_config *cfg = dev->config;

	if (sys_read32(cfg->base + UART_STATUS) & STATUS_RX_EMPTY) {
		return -1;
	}
	*c = (unsigned char)sys_read32(cfg->base + UART_RX);
	return 0;
}

static void uart_ibex_demo_poll_out(const struct device *dev, unsigned char c)
{
	const struct uart_ibex_demo_config *cfg = dev->config;

	while (sys_read32(cfg->base + UART_STATUS) & STATUS_TX_FULL) {
	}
	sys_write32(c, cfg->base + UART_TX);
}

static DEVICE_API(uart, uart_ibex_demo_api) = {
	.poll_in = uart_ibex_demo_poll_in,
	.poll_out = uart_ibex_demo_poll_out,
};

#define UART_IBEX_DEMO_INIT(n)                                                                     \
	static const struct uart_ibex_demo_config uart_ibex_demo_config_##n = {                    \
		.base = DT_INST_REG_ADDR(n),                                                       \
	};                                                                                         \
	DEVICE_DT_INST_DEFINE(n, NULL, NULL, NULL, &uart_ibex_demo_config_##n, PRE_KERNEL_1,       \
			      CONFIG_SERIAL_INIT_PRIORITY, &uart_ibex_demo_api);

DT_INST_FOREACH_STATUS_OKAY(UART_IBEX_DEMO_INIT)
