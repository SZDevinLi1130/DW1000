# DW1000 Device ID 读取测试 Demo - 需求与输出记录

## 项目概述

- **平台**: nRF54L15 (nRF54L15 DK)
- **SDK**: NCS v3.2.3
- **目标**: 通过 SPI 读取 DW1000 UWB 模块的 DEVICE_ID 寄存器 (0x00)，验证通信正常
- **期望值**: `0xDECA0130`

## 一、需求记录

### 1.1 硬件需求

| 项目 | 说明 |
|------|------|
| MCU 板 | nRF54L15 DK (CPUAPP 核, Non-Secure) |
| UWB 模块 | Decawave DW1000 模块 |
| 连接方式 | SPI 总线直连 |

#### 引脚连接

| nRF54L15 DK 引脚 | DW1000 引脚 | 功能 |
|:---:|:---:|:---:|
| P2.1 | SPI_CLK | SPI 时钟 |
| P2.2 | SPI_MOSI | SPI 主机输出/从机输入 |
| P2.4 | SPI_MISO | SPI 主机输入/从机输出 |
| P2.3 | SPI_CS | SPI 片选 (低电平有效) |
| P1.11 | IRQ | 中断 (暂未使用) |
| P1.12 | RST | 硬件复位 (低电平有效) |
| VDD (3.3V) | VCC | 电源 |
| GND | GND | 地 |

> **注意**: 以上引脚为默认配置，如需调整请在 `boards/nrf54l15dk_nrf54l15_cpuapp_ns.overlay` 中修改。

### 1.2 软件需求

| 项目 | 说明 |
|------|------|
| OS | Zephyr RTOS (NCS 3.2.3) |
| 驱动 | SPI (nRF SPIM), GPIO |
| 功能 | SPI 读写 DW1000 寄存器, 读取 DEVICE_ID |
| 输出 | 日志输出至 UART 控制台 |

### 1.3 工程结构

```
dw1000_read_id/
├── CMakeLists.txt                              # 构建文件
├── prj.conf                                    # Kconfig 配置
├── boards/
│   └── nrf54l15dk_nrf54l15_cpuapp_ns.overlay   # 设备树覆盖 (添加 DW1000 节点)
├── src/
│   └── main.c                                  # 主程序
└── modify.md                                   # 本记录文件
```

## 二、DW1000 SPI 协议摘要

### 2.1 事务头格式

| Bit | 功能 |
|:---:|:---:|
| 7 | **写标志**: 1=写, 0=读 |
| 6 | **子地址标志**: 1=有子地址/偏移 |
| 5:0 | **寄存器地址** (范围 0x00~0x3F) |

### 2.2 读事务

```
MOSI: [头字节(reg_addr)] [0xFF x N]
MISO: [忽略]             [数据 x N]
```

其中 N = 要读取的字节数。

### 2.3 写事务

```
MOSI: [头字节(reg_addr | 0x80)] [数据 x N]
MISO: [忽略]                    [忽略]
```

### 2.4 DEVICE_ID 寄存器

| 字段 | 描述 |
|:---|:---|
| 地址 | 0x00 |
| 长度 | 4 字节 (uint32, 小端) |
| 期望值 | 0xDECA0130 |
| RIDTAG | 0xDECA (bit[31:16]) |
| MODEL | 0x01 (bit[15:8]) |
| VER | bit[7:4] |
| REV | bit[3:0] |

## 三、构建与烧录

### 3.1 环境准备

确保已安装 NCS v3.2.3 并设置好 Zephyr 环境:

```powershell
# 设置 Zephyr 环境
cd C:\ncs\v3.2.3
west init -l
west update
```

### 3.2 构建

```powershell
cd C:\ncs\v3.2.3\dw1000_read_id
west build -b nrf54l15dk_nrf54l15_cpuapp_ns
```

### 3.3 烧录

```powershell
west flash
```

### 3.4 查看输出

使用串口工具 (115200 波特率) 连接 UART20 (P1.4 TX, P1.5 RX)，预期输出:

```
*** Booting Zephyr OS build v3.2.3 ***
[00:00:00.000,000] <inf> dw1000_demo: DW1000 Read ID Demo starting...
[00:00:00.000,000] <inf> dw1000_demo: Main thread exiting, dw1000_demo thread running...
[00:00:00.000,000] <inf> dw1000_demo: ===== DW1000 Device ID Reader =====
[00:00:00.000,000] <inf> dw1000_demo: Resetting DW1000...
[00:00:00.020,000] <inf> dw1000_demo: DW1000 reset done
[00:00:00.020,000] <inf> dw1000_demo: DW1000 DEVICE_ID = 0xDECA0130
[00:00:00.020,000] <inf> dw1000_demo: >>> Device ID MATCH! (DECA0130) <<<
[00:00:02.020,000] <inf> dw1000_demo: DW1000 DEVICE_ID = 0xDECA0130
[00:00:02.020,000] <inf> dw1000_demo: >>> Device ID MATCH! (DECA0130) <<<
...
```

## 四、程序逻辑说明

### 4.1 主流程

1. `main()` 函数启动测试线程 `dw1000_demo` 后立即返回。
2. `dw1000_thread` 测试线程执行:
   - 调用 `dw1000_reset()` 硬件复位 DW1000 芯片
   - 循环每隔 2 秒读取一次 DEVICE_ID 寄存器
   - 打印 DEVICE_ID 值并校验是否等于 `0xDECA0130`

### 4.2 SPI 读取流程

```
dw1000_read_dev_id()
  └─ dw1000_spi_read_reg(reg=0x00, buf, len=4)
       └─ spi_transceive(spi_dev, &spi_cfg, &tx, &rx)
            ├─ TX: [0x00, 0xFF, 0xFF, 0xFF, 0xFF]
            └─ RX: [dummy, data0, data1, data2, data3]
                    → 跳过第一个字节 (dummy)，后 4 字节为 DEVICE_ID
```

### 4.3 SPI 配置参数

| 参数 | 值 |
|:---|:---|
| 频率 | 2 MHz (DW1000 初始化模式) |
| 字长 | 8 bit |
| 模式 | SPI Mode 0 (CPOL=0, CPHA=0) |
| 位序 | MSB first |
| CS 控制 | 硬件自动控制 (由 nRF SPIM 外设驱动) |

## 五、可能的故障排查

| 现象 | 可能原因 | 解决方法 |
|:---|:---|:---|
| SPI 传输错误 (-EIO) | 引脚连接错误 | 检查硬件接线 |
| Device ID = 0x00000000 | DW1000 未上电或复位异常 | 检查电源和 RST 时序 |
| Device ID = 0xFFFFFFFF | SPI 通信故障 | 检查 SPI 引脚/频率/模式 |
| Device ID 不稳定 | 电源噪声或 SPI 速率过高 | 降低 SPI 频率至 1MHz 测试 |

## 六、变更历史

| 日期 | 版本 | 变更内容 |
|:---:|:---:|:---:|
| 2026-06-22 | v1.0 | 初始版本 - 完成 DW1000 Device ID 读取 demo |
