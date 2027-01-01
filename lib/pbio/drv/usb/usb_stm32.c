// SPDX-License-Identifier: MIT
// Copyright (c) 2022-2026 The Pybricks Authors

// Main file for STM32F4 USB driver.

#include <pbdrv/config.h>

#if PBDRV_CONFIG_USB_STM32F4

#include <string.h>
#include <stdbool.h>

#include "pbio_os_config.h"

#include STM32_HAL_H
#include STM32_HAL_PCD_EX_H
#include <usbd_core.h>
#include <usbd_desc.h>
#include <usbd_pybricks.h>

#include <pbio/bluetooth.h>
#include <pbio/serial.h>
#include <pbio/protocol.h>
#include <pbio/os.h>
#include <pbio/util.h>
#include <pbio/version.h>
#include <pbsys/command.h>
#include <pbsys/config.h>
#include <pbsys/status.h>
#include <pbsys/storage.h>

#include "../charger/charger.h"
#include <pbdrv/usb.h>
#include "./usb_stm32.h"

// These buffers need to be 32-bit aligned because the USB driver moves data
// to/from FIFOs in 32-bit chunks.
static uint8_t usb_in_buf[USBD_PYBRICKS_MAX_PACKET_SIZE] __aligned(4);
static volatile uint32_t usb_in_sz;
static uint32_t usb_in_pos;
static volatile bool transmitting;

static USBD_HandleTypeDef husbd;
static PCD_HandleTypeDef hpcd;

static volatile bool vbus_active;
static pbdrv_usb_bcd_t pbdrv_usb_bcd;

/**
 * Waits for USB to be plugged in and runs battery charger detection task.
 *
 * Based on HAL_PCDEx_BCD_VBUSDetect().
 *
 * @param [in]  pt  The protothread.
 */
pbio_error_t pbdrv_usb_wait_until_configured(pbio_os_state_t *state) {
    static pbio_os_timer_t timer;
    #if defined(STM32H5)
    USB_DRD_TypeDef *USBx = hpcd.Instance;
    #else
    USB_OTG_GlobalTypeDef *USBx = hpcd.Instance;
    #endif

    PBIO_OS_ASYNC_BEGIN(state);

    pbdrv_usb_bcd = PBDRV_USB_BCD_NONE;

    // Wait until USB plugged in.
    PBIO_OS_AWAIT_UNTIL(state, vbus_active);

    // Disable all other USB functions.
    HAL_PCDEx_ActivateBCD(&hpcd);

    #if defined(STM32H5)
    static bool dppu_was_enabled;

    // HAL_PCDEx_BCD_ActivateBCD() has already set USB_OTG_GCCFG_BCDEN.

    // BCD should run with USB pull-up disabled. Since USB device mode may
    // already be initialized in our stack, temporarily clear DPPU while
    // running detection and restore it afterwards.
    dppu_was_enabled = (USBx->BCDR & USB_BCDR_DPPU) != 0;
    if (dppu_was_enabled) {
        USBx->BCDR &= ~USB_BCDR_DPPU;
        PBIO_OS_AWAIT_MS(state, &timer, 20);
    }

    // Wait Detect flag or a timeout.
    pbio_os_timer_set(&timer, 1000);
    PBIO_OS_AWAIT_UNTIL(state, (USBx->BCDR & USB_BCDR_DCDET) || pbio_os_timer_is_expired(&timer));
    if (pbio_os_timer_is_expired(&timer)) {
        if (dppu_was_enabled) {
            USBx->BCDR |= USB_BCDR_DPPU;
        }
        HAL_PCDEx_DeActivateBCD(&hpcd);
        pbdrv_usb_bcd = PBDRV_USB_BCD_NONSTANDARD;

        return PBIO_SUCCESS;
    }

    /* Wait for Min DCD Timeout */
    PBIO_OS_AWAIT_MS(state, &timer, 300);

    /* Primary detection: checks if connected to Standard Downstream Port
    (without charging capability) */
    USBx->BCDR &= ~USB_BCDR_DCDEN;
    PBIO_OS_AWAIT_MS(state, &timer, 50);
    USBx->BCDR |= USB_BCDR_PDEN;
    PBIO_OS_AWAIT_MS(state, &timer, 50);

    /* If Charger detect ? */
    if ((USBx->BCDR & USB_BCDR_PDET) == USB_BCDR_PDET) {
        /* Start secondary detection to check connection to Charging Downstream
        Port or Dedicated Charging Port */
        USBx->BCDR &= ~USB_BCDR_PDEN;
        PBIO_OS_AWAIT_MS(state, &timer, 50);
        USBx->BCDR |= USB_BCDR_SDEN;
        PBIO_OS_AWAIT_MS(state, &timer, 50);

        /* If CDP ? */
        if ((USBx->BCDR & USB_BCDR_SDET) == USB_BCDR_SDET) {
            /* Dedicated Downstream Port DCP */
            pbdrv_usb_bcd = PBDRV_USB_BCD_DEDICATED_CHARGING;
        } else {
            /* Charging Downstream Port CDP */
            pbdrv_usb_bcd = PBDRV_USB_BCD_CHARGING_DOWNSTREAM;
        }
    } else { /* NO */
        /* Standard Downstream Port */
        pbdrv_usb_bcd = PBDRV_USB_BCD_STANDARD_DOWNSTREAM;
    }

    if (dppu_was_enabled) {
        USBx->BCDR |= USB_BCDR_DPPU;
    }
    #else
    // Enable Data Contact Detect.
    USBx->GCCFG |= USB_OTG_GCCFG_DCDEN;

    // Wait Detect flag or a timeout.
    pbio_os_timer_set(&timer, 1000);
    PBIO_OS_AWAIT_UNTIL(state, (USBx->GCCFG & USB_OTG_GCCFG_DCDET) || pbio_os_timer_is_expired(&timer));
    if (pbio_os_timer_is_expired(&timer)) {
        USBx->GCCFG &= ~USB_OTG_GCCFG_DCDEN;
        HAL_PCDEx_DeActivateBCD(&hpcd);
        pbdrv_usb_bcd = PBDRV_USB_BCD_NONSTANDARD;
        return PBIO_SUCCESS;
    }

    // Correct response received.
    PBIO_OS_AWAIT_MS(state, &timer, 100);

    // Primary detection: checks if connected to Standard Downstream Port
    // without charging capability.
    USBx->GCCFG &= ~USB_OTG_GCCFG_DCDEN;
    USBx->GCCFG |= USB_OTG_GCCFG_PDEN;

    PBIO_OS_AWAIT_MS(state, &timer, 100);

    if (!(USBx->GCCFG & USB_OTG_GCCFG_PDET)) {
        /* Case of Standard Downstream Port */
        USBx->GCCFG &= ~USB_OTG_GCCFG_PDEN;
        pbdrv_usb_bcd = PBDRV_USB_BCD_STANDARD_DOWNSTREAM;
    } else {
        /* start secondary detection to check connection to Charging Downstream
        Port or Dedicated Charging Port */
        USBx->GCCFG &= ~USB_OTG_GCCFG_PDEN;
        USBx->GCCFG |= USB_OTG_GCCFG_SDEN;

        PBIO_OS_AWAIT_MS(state, &timer, 100);

        if ((USBx->GCCFG) & USB_OTG_GCCFG_SDET) {
            /* case Dedicated Charging Port  */
            pbdrv_usb_bcd = PBDRV_USB_BCD_DEDICATED_CHARGING;
        } else {
            /* case Charging Downstream Port  */
            pbdrv_usb_bcd = PBDRV_USB_BCD_CHARGING_DOWNSTREAM;
        }

        USBx->GCCFG &= ~USB_OTG_GCCFG_SDEN;
    }
    #endif

    // enable all other USB functions
    HAL_PCDEx_DeActivateBCD(&hpcd);

    // USB was unplugged in the middle of all this, so start over.
    if (!vbus_active) {
        PBIO_OS_ASYNC_RESET(state);
        pbio_os_request_poll();
        return PBIO_ERROR_AGAIN;
    }

    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

bool pbdrv_usb_is_ready(void) {
    return vbus_active && pbdrv_usb_bcd != PBDRV_USB_BCD_NONE;
}

pbdrv_usb_bcd_t pbdrv_usb_get_bcd(void) {
    return pbdrv_usb_bcd;
}

/**
 * Callback for connecting USB OTG FS interrupt in platform.c.
 */
void pbdrv_usb_stm32_handle_otg_fs_irq(void) {
    HAL_PCD_IRQHandler(&hpcd);
}

/**
 * Callback for connecting VBUS interrupt in platform.c.
 *
 * @param [in]  active  True indicates VBUS is active (5V power is present),
 *                      otherwise false.
 */
void pbdrv_usb_stm32_handle_vbus_irq(bool active) {
    vbus_active = active;
    pbio_os_request_poll();
}

static void pbdrv_usb_stm32_reset_tx_state(void) {
    transmitting = false;
}

/**
  * @brief  Pybricks_Itf_Init
  *         Initializes the Pybricks media low layer
  * @param  None
  * @retval Result of the operation: USBD_OK if all operations are OK else USBD_FAIL
  */
static USBD_StatusTypeDef Pybricks_Itf_Init(void) {
    USBD_Pybricks_SetRxBuffer(&husbd, usb_in_buf);
    usb_in_sz = 0;
    usb_in_pos = 0;
    pbdrv_usb_stm32_reset_tx_state();

    return USBD_OK;
}

/**
  * @brief  Pybricks_Itf_DeInit
  *         DeInitializes the Pybricks media low layer
  * @param  None
  * @retval Result of the operation: USBD_OK if all operations are OK else USBD_FAIL
  */
static USBD_StatusTypeDef Pybricks_Itf_DeInit(void) {
    pbdrv_usb_stm32_reset_tx_state();
    return USBD_OK;
}

/**
  * @brief  Pybricks_Itf_DataRx
  *         Data received over USB OUT endpoint are sent over Pybricks interface
  *         through this function.
  * @param  Buf: Buffer of data to be transmitted
  * @param  Len: Number of data received (in bytes)
  * @retval Result of the operation: USBD_OK if all operations are OK else USBD_FAIL
  */
static USBD_StatusTypeDef Pybricks_Itf_Receive(uint8_t *Buf, uint32_t Len) {

    usb_in_sz = Len;
    pbio_os_request_poll();
    return USBD_OK;
}

/**
  * @brief  Pybricks_Itf_TransmitCplt
  *         Data transmitted callback
  *
  * @note
  *         This function is IN transfer complete callback used to inform user that
  *         the submitted Data is successfully sent over USB.
  *
  * @param  Buf: Buffer of data that was transmitted
  * @param  Len: Number of data transmitted (in bytes)
  * @retval Result of the operation: USBD_OK if all operations are OK else USBD_FAIL
  */
static USBD_StatusTypeDef Pybricks_Itf_TransmitCplt(uint8_t *Buf, uint32_t Len, uint8_t epnum) {
    transmitting = false;
    pbio_os_request_poll();
    return USBD_OK;
}

static USBD_StatusTypeDef Pybricks_Itf_SetControlLineState(bool dtr) {
    // The DTR signal indicates whether a host application has opened the serial
    // port. This is the USB analog of a BLE host subscribing to notifications.
    pbio_serial_port_changed(PBSYS_HOST_TRANSPORT_TYPE_USB, dtr);
    return USBD_OK;
}

USBD_Pybricks_ItfTypeDef USBD_Pybricks_fops = {
    .Init = Pybricks_Itf_Init,
    .DeInit = Pybricks_Itf_DeInit,
    .Receive = Pybricks_Itf_Receive,
    .TransmitCplt = Pybricks_Itf_TransmitCplt,
    .SetControlLineState = Pybricks_Itf_SetControlLineState,
};

#if defined(STM32F4)

/**
 * Checks if the hardware is still sending a message.
 *
 * @param [in]  ep      The IN endpoint registers.
 * @return              False if there is nothing to send, including when the
 *                      bus was reset or USB was unplugged, otherwise true.
 */
static bool pbdrv_usb_stm32_is_sending(USB_OTG_INEndpointTypeDef *ep) {
    return transmitting && vbus_active && (ep->DIEPCTL & USB_OTG_DIEPCTL_EPENA);
}

pbio_error_t pbdrv_usb_tx_reset(pbio_os_state_t *state) {

    const uint32_t ep_num = USBD_PYBRICKS_IN_EP & 0xF;
    USB_OTG_GlobalTypeDef *USBx = hpcd.Instance;
    USB_OTG_INEndpointTypeDef *ep = USBx_INEP(ep_num);
    pbio_os_irq_flags_t irq_flags;

    PBIO_OS_ASYNC_BEGIN(state);

    // If the host is not reading, the old message is still in the hardware and
    // has to be removed before sending the next one. This is the "IN endpoint
    // disable" sequence from the reference manual.

    irq_flags = pbio_os_hook_disable_irq();
    if (transmitting) {
        // Keep the interrupt handler from adding more data or an empty packet.
        USBx_DEVICE->DIEPEMPMSK &= ~(1 << ep_num);
        husbd.ep_in[ep_num].total_length = 0;
    }
    if (pbdrv_usb_stm32_is_sending(ep)) {
        // The message may be completed between reading and writing the register.
        // Writing EPENA back could start it again.
        ep->DIEPCTL = (ep->DIEPCTL & ~USB_OTG_DIEPCTL_EPENA) | USB_OTG_DIEPCTL_SNAK;
    }
    pbio_os_hook_enable_irq(irq_flags);

    PBIO_OS_AWAIT_UNTIL(state, (ep->DIEPINT & USB_OTG_DIEPINT_INEPNE) || !pbdrv_usb_stm32_is_sending(ep));

    irq_flags = pbio_os_hook_disable_irq();
    if (pbdrv_usb_stm32_is_sending(ep)) {
        ep->DIEPCTL |= USB_OTG_DIEPCTL_EPDIS | USB_OTG_DIEPCTL_SNAK;
    }
    pbio_os_hook_enable_irq(irq_flags);

    PBIO_OS_AWAIT_WHILE(state, pbdrv_usb_stm32_is_sending(ep));

    // If the message was completed after all, there is nothing to flush.
    if (transmitting && vbus_active) {
        USBx->GRSTCTL = USB_OTG_GRSTCTL_TXFFLSH | (ep_num << USB_OTG_GRSTCTL_TXFNUM_Pos);
        PBIO_OS_AWAIT_WHILE(state, USBx->GRSTCTL & USB_OTG_GRSTCTL_TXFFLSH);
    }

    pbdrv_usb_stm32_reset_tx_state();

    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

#else // defined(STM32F4)

pbio_error_t pbdrv_usb_tx_reset(pbio_os_state_t *state) {
    pbdrv_usb_stm32_reset_tx_state();
    return PBIO_SUCCESS;
}

#endif // defined(STM32F4)

pbio_error_t pbdrv_usb_tx_message(pbio_os_state_t *state, const uint8_t *data, uint32_t size) {

    static pbio_os_timer_t timer;

    PBIO_OS_ASYNC_BEGIN(state);

    if (transmitting) {
        return PBIO_ERROR_BUSY;
    }

    transmitting = true;
    pbio_os_timer_set(&timer, PBDRV_USB_TRANSMIT_TIMEOUT);
    USBD_Pybricks_TransmitPacket(&husbd, (uint8_t *)data, size);
    PBIO_OS_AWAIT_UNTIL(state, !transmitting || pbio_os_timer_is_expired(&timer));

    if (pbio_os_timer_is_expired(&timer)) {
        return PBIO_ERROR_TIMEDOUT;
    }

    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

uint32_t pbdrv_usb_rx_read(uint8_t *data, uint32_t size) {

    if (!usb_in_sz) {
        return 0;
    }

    uint32_t count = usb_in_sz - usb_in_pos;
    if (count > size) {
        count = size;
    }
    memcpy(data, &usb_in_buf[usb_in_pos], count);
    usb_in_pos += count;

    if (usb_in_pos < usb_in_sz) {
        return count;
    }

    // Packet fully drained, prepare to receive the next one.
    usb_in_pos = 0;
    usb_in_sz = 0;
    USBD_Pybricks_ReceivePacket(&husbd);

    return count;
}

void pbdrv_usb_init(void) {
    // Link the driver data structures
    husbd.pData = &hpcd;
    hpcd.pData = &husbd;

    #if PBDRV_CONFIG_USB_CHARGE_ONLY
    USBD_Init(&husbd, NULL, 0);
    #else
    USBD_Pybricks_Desc_Init();
    USBD_Init(&husbd, &USBD_Pybricks_Desc, 0);
    USBD_RegisterClass(&husbd, &USBD_Pybricks_ClassDriver);
    USBD_Pybricks_RegisterInterface(&husbd, &USBD_Pybricks_fops);
    USBD_Start(&husbd);
    #endif
}

void pbdrv_usb_deinit(void) {
    USBD_Stop(&husbd);
    USBD_DeInit(&husbd);
}

#endif // PBDRV_CONFIG_USB_STM32F4
