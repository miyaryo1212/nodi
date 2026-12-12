/*
 * ch552.h - register definitions for the WCH CH552 (SDCC, mcs51)
 *
 * Written for this project from the CH552 datasheet (CH552DS1, V1F).
 * Only the registers and bits this firmware uses (plus a few neighbours)
 * are listed. Section numbers below refer to that datasheet.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef CH552_H
#define CH552_H

#include <stdint.h>

/* ---- 8051 core -------------------------------------------------------- */
__sfr __at(0x81) SP;
__sfr __at(0x82) DPL;
__sfr __at(0x83) DPH;
__sfr __at(0x87) PCON;
__sfr __at(0xD0) PSW;
__sfr __at(0xE0) ACC;
__sfr __at(0xF0) B;

/* ---- system (5.4, 8.2) ------------------------------------------------- */
__sfr __at(0xA1) SAFE_MOD;   /* write 0x55 then 0xAA to open safe mode   */
__sfr __at(0xB1) GLOBAL_CFG; /* safe mode only                           */
__sfr __at(0xB9) CLOCK_CFG;  /* safe mode only                           */

#define bOSC_EN_INT     0x80
#define MASK_SYS_CK_SEL 0x07
#define SYS_CK_SEL_6M   0x03 /* reset default */
#define SYS_CK_SEL_12M  0x04
#define SYS_CK_SEL_16M  0x05
#define SYS_CK_SEL_24M  0x06

/* ---- interrupts (9.1) -------------------------------------------------- */
__sfr __at(0xA8) IE;
__sbit __at(0xAF) EA;
__sbit __at(0xA9) ET0;
__sfr __at(0xE8) IE_EX;
__sbit __at(0xEA) IE_USB;

#define INT_NO_TMR0 1
#define INT_NO_USB  8

/* ---- GPIO (10.2) ------------------------------------------------------- */
__sfr __at(0x90) P1;
__sfr __at(0x92) P1_MOD_OC; /* 0 = push-pull, 1 = open drain             */
__sfr __at(0x93) P1_DIR_PU; /* push-pull: 1 = output                     */
__sfr __at(0xB0) P3;
__sfr __at(0x96) P3_MOD_OC;
__sfr __at(0x97) P3_DIR_PU;

/* ---- timer 0/1 (12.1) -------------------------------------------------- */
__sfr __at(0x88) TCON;
__sbit __at(0x8D) TF0;
__sbit __at(0x8C) TR0;
__sfr __at(0x89) TMOD;
__sfr __at(0x8A) TL0;
__sfr __at(0x8C) TH0;
__sfr __at(0xC9) T2MOD; /* bT0_CLK = 0 (reset): timer 0 counts Fsys/12   */

/* ---- USB global registers (16.2) --------------------------------------- */
__sfr __at(0xD8) USB_INT_FG;
__sbit __at(0xD8) UIF_BUS_RST;
__sbit __at(0xD9) UIF_TRANSFER;
__sbit __at(0xDA) UIF_SUSPEND;
__sbit __at(0xDC) UIF_FIFO_OV;
__sbit __at(0xDE) U_TOG_OK;
__sfr __at(0xD9) USB_INT_ST;
__sfr __at(0xDA) USB_MIS_ST;
__sfr __at(0xDB) USB_RX_LEN;
__sfr __at(0xE1) USB_INT_EN;
__sfr __at(0xE2) USB_CTRL;
__sfr __at(0xE3) USB_DEV_AD;

/* USB_INT_ST */
#define bUIS_TOG_OK      0x40
#define MASK_UIS_TOKEN   0x30
#define UIS_TOKEN_OUT    0x00
#define UIS_TOKEN_SOF    0x10
#define UIS_TOKEN_IN     0x20
#define UIS_TOKEN_SETUP  0x30
#define MASK_UIS_ENDP    0x0F

/* USB_MIS_ST */
#define bUMS_SUSPEND     0x04

/* USB_INT_EN */
#define bUIE_SUSPEND     0x04
#define bUIE_TRANSFER    0x02
#define bUIE_BUS_RST     0x01

/* USB_CTRL */
#define bUC_LOW_SPEED    0x40
#define bUC_DEV_PU_EN    0x20 /* device enable + internal 1.5k pull-up   */
#define bUC_INT_BUSY     0x08 /* NAK while UIF_TRANSFER is pending       */
#define bUC_RESET_SIE    0x04
#define bUC_CLR_ALL      0x02
#define bUC_DMA_EN       0x01

/* USB_DEV_AD */
#define MASK_USB_ADDR    0x7F

/* ---- USB device / endpoint registers (16.3) ---------------------------- */
__sfr __at(0xD1) UDEV_CTRL;
__sfr __at(0xD2) UEP1_CTRL;
__sfr __at(0xD3) UEP1_T_LEN;
__sfr __at(0xDC) UEP0_CTRL;
__sfr __at(0xDD) UEP0_T_LEN;
__sfr __at(0xEA) UEP4_1_MOD;
__sfr __at(0xEB) UEP2_3_MOD;
__sfr __at(0xEC) UEP0_DMA_L;
__sfr __at(0xED) UEP0_DMA_H;
__sfr __at(0xEE) UEP1_DMA_L;
__sfr __at(0xEF) UEP1_DMA_H;

/* UDEV_CTRL */
#define bUD_PD_DIS       0x80 /* 1 = internal pull-downs off             */
#define bUD_LOW_SPEED    0x04
#define bUD_PORT_EN      0x01

/* UEPn_CTRL */
#define bUEP_R_TOG       0x80 /* expected toggle for OUT / SETUP         */
#define bUEP_T_TOG       0x40 /* toggle to send for IN                   */
#define bUEP_AUTO_TOG    0x10 /* endpoints 1..3 only                     */
#define MASK_UEP_R_RES   0x0C
#define UEP_R_RES_ACK    0x00
#define UEP_R_RES_NAK    0x08
#define UEP_R_RES_STALL  0x0C
#define MASK_UEP_T_RES   0x03
#define UEP_T_RES_ACK    0x00
#define UEP_T_RES_NAK    0x02
#define UEP_T_RES_STALL  0x03

/* UEP4_1_MOD */
#define bUEP1_RX_EN      0x80
#define bUEP1_TX_EN      0x40

/* ---- memory map (6.1, 6.2) --------------------------------------------- */
#define BOOT_LOAD_ADDR   0x3800 /* factory USB bootloader entry          */

#endif /* CH552_H */
