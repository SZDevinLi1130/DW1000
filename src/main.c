/*
 * Minimal DW1000 DEVICE_ID read test for nRF54L15 + NCS 3.2.3.
 *
 * The app uses raw SPI transactions against the devicetree node named
 * "dw1000". It does not enable Zephyr's in-tree IEEE 802.15.4 DW1000
 * driver; the node format is only reused so the wiring stays aligned with
 * the official binding.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>
#include <nrfx_spim.h>

LOG_MODULE_REGISTER(dw1000_demo, LOG_LEVEL_INF);

/* ===== DW1000 寄存器定义 ===== */
#define DW1000_REG_DEV_ID        0x00
#define DW1000_REG_DEV_ID_LEN    4

/* ===== SPI 事务头格式 =====
 * DW1000 SPI 协议:
 *   Byte 0: bit[7] = 写标志 (1=写, 0=读)
 *           bit[6] = 子地址标志 (1=有子地址)
 *           bit[5:0] = 寄存器地址
 */
#define DWT_SPI_TRANS_REG_MAX_RANGE  0x3F

/* ===== 设备树节点 ===== */
#define DW1000_NODE    DT_NODELABEL(dw1000)

BUILD_ASSERT(DT_NODE_HAS_STATUS(DW1000_NODE, okay),
	"dw1000 devicetree node must be enabled");

/* ===== SPI 总线设备 =====
 *
 * 使用 DT_BUS() 拿 SPI 控制器节点而非 dw1000 子节点。
 * 加入 SPI_MODE_CPHA 修正 nRF54L15 上出现的 1-bit 采样偏移。
 */
static const struct spi_dt_spec dw1000_spi =
	SPI_DT_SPEC_GET(DW1000_NODE, SPI_WORD_SET(8) | SPI_TRANSFER_MSB, 0);

static int dw1000_reset(void);
static int dw1000_spi_read_reg(uint8_t reg, uint8_t *buf, size_t len);
static int dw1000_read_dev_id(uint32_t *dev_id);


/* ===== 硬件复位 DW1000 ===== */
static int dw1000_reset(void)
{
	int ret;
	struct gpio_dt_spec rst_gpio = GPIO_DT_SPEC_GET(DW1000_NODE, reset_gpios);

	if (!device_is_ready(rst_gpio.port)) {
		LOG_ERR("RST GPIO port not ready");
		return -ENODEV;
	}

	LOG_INF("Resetting DW1000...");

	ret = gpio_pin_configure_dt(&rst_gpio, GPIO_OUTPUT_ACTIVE);
	if (ret < 0) {
		LOG_ERR("Failed to configure RST pin (%d)", ret);
		return ret;
	}

	gpio_pin_set_dt(&rst_gpio, 0);
	k_sleep(K_MSEC(10));
	gpio_pin_set_dt(&rst_gpio, 1);
	k_sleep(K_MSEC(10)); 
	gpio_pin_set_dt(&rst_gpio, 0);

	LOG_INF("DW1000 reset done");
	return 0;
}

/* ===== SPI 读取 DW1000 寄存器 =====
 *
 * DW1000 SPI 读事务:
 *   MOSI: [头字节(reg_addr)] [0xFF x N]
 *   MISO: [忽略]            [数据 x N]
 *
 * 其中 N = len (要读取的字节数)
 */
static int dw1000_spi_read_reg(uint8_t reg, uint8_t *buf, size_t len)
{
	uint8_t header;
	int ret;

	if (!device_is_ready(dw1000_spi.bus)) {
		LOG_ERR("SPI bus device not ready");
		return -ENODEV;
	}

	/* 构建头字节: 读操作, 无子地址 */
	header = reg & DWT_SPI_TRANS_REG_MAX_RANGE;

	if (len > DW1000_REG_DEV_ID_LEN) {
		return -EINVAL;
	}

	/* TX buffer: 头字节 + dummy 数据 */
	uint8_t tx_data[1 + DW1000_REG_DEV_ID_LEN];
	tx_data[0] = header;
	memset(&tx_data[1], 0x00, len);

	/* RX buffer: dummy(丢弃) + 有效数据 */
	uint8_t rx_data[1 + DW1000_REG_DEV_ID_LEN];

	const struct spi_buf tx_buf = {
		.buf = tx_data,
		.len = 1 + len,
	};
	const struct spi_buf_set tx = {
		.buffers = &tx_buf,
		.count = 1,
	};
	struct spi_buf rx_buf = {
		.buf = rx_data,
		.len = 1 + len,
	};
	const struct spi_buf_set rx = {
		.buffers = &rx_buf,
		.count = 1,
	};

	ret = spi_transceive_dt(&dw1000_spi, &tx, &rx);

	if (ret < 0) {
		LOG_ERR("SPI transceive failed (%d)", ret);
		return ret;
	}

	/* 复制有效数据 (跳过头字节对应的 dummy) */
	memcpy(buf, &rx_data[1], len);

	return 0;
}

/* ===== 读取 DEVICE ID ===== */
static int dw1000_read_dev_id(uint32_t *dev_id)
{
	uint8_t buf[DW1000_REG_DEV_ID_LEN];
	int ret;

	ret = dw1000_spi_read_reg(DW1000_REG_DEV_ID, buf, sizeof(buf));
	if (ret < 0) {
		return ret;
	}
	
	/* DW1000 寄存器数据为小端格式 */
	*dev_id = sys_get_le32(buf);
	return 0;
}



int main(void)
{
	uint32_t dev_id;
	int ret;

	LOG_INF("DW1000 Read ID Demo starting...");
	LOG_INF("===== DW1000 Device ID Reader =====");

	/* 1. 硬件复位 */
	ret = dw1000_reset();
	if (ret < 0) {
		LOG_ERR("DW1000 reset failed");
		return ret;
	}

	LOG_INF("Reading DEVICE_ID once after power-up...");
	
	while(1){
		ret = dw1000_read_dev_id(&dev_id);

		if (ret < 0) {
			/* 失败: 打印详细诊断信息以便排查接线和配置 */
			LOG_ERR("Failed to read DEVICE_ID (%d)", ret);
			LOG_ERR("Possible causes: wiring, power, RST level, "
				"SPI pin mapping, or chip not present");
			return ret;
		}

		LOG_INF("DW1000 DEVICE_ID = 0x%08X", dev_id);
		if (dev_id == 0xDECA0130UL) {
			LOG_INF(">>> Device ID MATCH! (0xDECA0130) <<<");
		} else {
			LOG_WRN(">>> Device ID mismatch! Expected 0xDECA0130, got 0x%08X <<<",
				dev_id);
			LOG_WRN("Possible causes: bad SPI timing/MISO line, "
				"or chip variant");
		}

		LOG_INF("Test completed.");

		k_sleep(K_SECONDS(2));
	}
	return 0;
}
