// SPDX-License-Identifier: BSD-2-Clause-Patent
// ktm (OnePlus Ace 6 / PLQ110) touch board parameters.
// Every value is derived from the device's live DTB (ktm-b-matched.dtb) and the extracted
// vendor touch modules; the reference shapes are PaganiInput's PaganiPeripherals.h.
#pragma once

// ---- QUPV3_1 GENI SPI (the touch controller's bus) ---------------------------
// live DT: /soc/qcom,qupv3_1_geni_se@ac0000/spi@a90000, reg <0xa90000 0x4000>
#define KTM_GCC_BASE 0x100000ULL
#define KTM_TOUCH_SE 0xa90000ULL
#define KTM_TOUCH_SE_SIZE 0x4000
#define KTM_TOUCH_WRAPPER 0xac0000ULL
#define KTM_TOUCH_WRAPPER_SIZE 0x1000
#define KTM_TOUCH_HZ 19000000
#define KTM_TOUCH_CS_DELAY 50
#define KTM_TOUCH_WORD_DELAY 0
// The live SPI node carries no iommus property: the engine runs in FIFO (PIO) mode.
#define KTM_TOUCH_USE_DMA 0

// ---- TLMM pins ---------------------------------------------------------------
// Two register windows describe the same pads on this board:
//   - the live Android device tree uses pinctrl@f000000 ("qcom,sun-tlmm", 0x202000)
//   - the bootloader device tree uses pinctrl@f100000 ("qcom,pakala-pinctrl", 0x100000)
// Reads and writes through the f000000 window stall the AP bus under XNU, while the
// f100000 window answers (the pre-round-42 probe wrote pin 161/162 there for many
// rounds without a fault). The base is therefore selectable and defaults to the
// window that actually answers: ktm-touch-base=0 selects f000000, 1 selects f100000.
#define KTM_TLMM_BASE_SUN 0xf000000ULL
#define KTM_TLMM_BASE_PAKALA 0xf100000ULL
#define KTM_TLMM_SIZE 0x100000ULL
// ctl register fields (pinctrl-msm tlmm layout)
#define KTM_TLMM_CTL_PULL_SHIFT 0
#define KTM_TLMM_CTL_FUNC_SHIFT 2
#define KTM_TLMM_CTL_DRV_SHIFT 6
#define KTM_TLMM_CTL_OE (1u << 9)
// io register bits
#define KTM_TLMM_IO_IN (1u << 0)
#define KTM_TLMM_IO_OUT (1u << 1)
#define KTM_TOUCH_RESET 161
#define KTM_TOUCH_ATTN 162
#define KTM_TOUCH_RESET_MS 10
#define KTM_TOUCH_STARTUP_MS 100

// QUP1 SE4 SPI lanes. live DT pinctrl qupv3_se4_spi_{miso,mosi,clk,cs}_active maps
// gpio48..51 to qup1_se4_l0..l3, the first alternate function of each pad
// (function 0 is plain gpio). The probe must select it, otherwise the serial
// engine shifts into pads that are not connected to it and MISO stays idle.
#define KTM_TOUCH_SPI_MISO 48
#define KTM_TOUCH_SPI_MOSI 49
#define KTM_TOUCH_SPI_CLK 50
#define KTM_TOUCH_SPI_CS 51
#define KTM_TOUCH_SPI_FUNC 1

// ---- RPMh power ---------------------------------------------------------------
// live DT: power,vddi-supply = pm_humu_l4 (ldob4, 1.800 V), vdd-supply = pm_humu_l9 (ldob9, 3.000 V)
#define KTM_TOUCH_RSC 0x16520000ULL
#define KTM_TOUCH_RSC_SIZE 0x10000
#define KTM_CMD_DB 0x81c60000ULL
#define KTM_CMD_DB_SIZE 0x20000
#define KTM_TOUCH_VDD "ldob4"
#define KTM_TOUCH_VCC "ldob9"
#define KTM_TOUCH_VDD_MV 1800
#define KTM_TOUCH_VCC_MV 3000
#define KTM_TOUCH_POWER_MS 200

// ---- Panel geometry -----------------------------------------------------------
// live DT: device,resolution = <0x4f80 0xaf00>
#define KTM_TOUCH_MAX_X 20352
#define KTM_TOUCH_MAX_Y 44800
#define KTM_TOUCH_EDGE_PIXELS 48

// SPMI PMIC arbiter (sun.dtsi): the touch AVDD rail is switched by PM8550VE_I GPIO3, which
// only the SPMI bus can reach. PPID = (spmi slave id << 8) | (peripheral base >> 8);
// PM8550VE_I is qcom,pm8550ve@8. GPIO1 starts at 0x8800; each pin
// occupies 0x100 bytes, so GPIO3 is at 0x8a00 (PPID 0x88a).
#define KTM_SPMI_CORE 0xc400000ULL
#define KTM_SPMI_CORE_SIZE 0x3000ULL
#define KTM_SPMI_CNFG 0xc42d000ULL
#define KTM_SPMI_CNFG_SIZE 0x4000ULL
#define KTM_SPMI_OBS 0xc440000ULL
#define KTM_SPMI_OBS_SIZE 0x80000ULL
#define KTM_SPMI_EE 0
#define KTM_SPMI_GPIO_BASE_PPID 0x888
#define KTM_SPMI_AVDD_PPID (KTM_SPMI_GPIO_BASE_PPID + 2)
#define KTM_SPMI_CHNLS 0xc500000ULL
#define KTM_SPMI_CHNLS_SIZE 0x400000ULL
