/*
 * Stand-in for src/ch552.h when src/usb.c is compiled on the host: every
 * register is an ordinary variable, so tests/test_usb.c can play the part
 * of the USB controller. It models only what the test needs; it does not
 * prove that the real controller behaves the same way.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef CH552_H
#define CH552_H

#include <stdint.h>

/* SDCC keywords */
#define __xdata
#define __idata
#define __code
#define __at(address)
#define __interrupt(number)

#define REG(name) extern uint8_t name
REG(USB_INT_FG);
REG(UIF_BUS_RST);
REG(UIF_TRANSFER);
REG(UIF_SUSPEND);
REG(U_TOG_OK);
REG(USB_INT_ST);
REG(USB_MIS_ST);
REG(USB_RX_LEN);
REG(USB_INT_EN);
REG(USB_CTRL);
REG(USB_DEV_AD);
REG(UDEV_CTRL);
REG(UEP1_CTRL);
REG(UEP1_T_LEN);
REG(UEP0_CTRL);
REG(UEP0_T_LEN);
REG(UEP4_1_MOD);
REG(UEP2_3_MOD);
REG(UEP0_DMA_L);
REG(UEP0_DMA_H);
REG(UEP1_DMA_L);
REG(UEP1_DMA_H);
REG(IE_USB);
#undef REG

#define INT_NO_USB       8

/* The bit values below are copied from src/ch552.h. */
#define bUIS_TOG_OK      0x40
#define MASK_UIS_TOKEN   0x30
#define UIS_TOKEN_OUT    0x00
#define UIS_TOKEN_SOF    0x10
#define UIS_TOKEN_IN     0x20
#define UIS_TOKEN_SETUP  0x30
#define MASK_UIS_ENDP    0x0F
#define bUMS_SUSPEND     0x04
#define bUIE_SUSPEND     0x04
#define bUIE_TRANSFER    0x02
#define bUIE_BUS_RST     0x01
#define bUC_LOW_SPEED    0x40
#define bUC_DEV_PU_EN    0x20
#define bUC_INT_BUSY     0x08
#define bUC_RESET_SIE    0x04
#define bUC_CLR_ALL      0x02
#define bUC_DMA_EN       0x01
#define MASK_USB_ADDR    0x7F
#define bUD_PD_DIS       0x80
#define bUD_LOW_SPEED    0x04
#define bUD_PORT_EN      0x01
#define bUEP_R_TOG       0x80
#define bUEP_T_TOG       0x40
#define bUEP_AUTO_TOG    0x10
#define MASK_UEP_R_RES   0x0C
#define UEP_R_RES_ACK    0x00
#define UEP_R_RES_NAK    0x08
#define UEP_R_RES_STALL  0x0C
#define MASK_UEP_T_RES   0x03
#define UEP_T_RES_ACK    0x00
#define UEP_T_RES_NAK    0x02
#define UEP_T_RES_STALL  0x03
#define bUEP1_RX_EN      0x80
#define bUEP1_TX_EN      0x40

#endif /* CH552_H */
