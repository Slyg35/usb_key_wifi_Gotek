#ifndef _TUSB_CONFIG_H_
#define _TUSB_CONFIG_H_

#ifdef __cplusplus
extern "C" {
#endif

//--------------------------------------------------------------------
// COMMON CONFIGURATION
//--------------------------------------------------------------------

// Définition du MCU (RP2040) et de l'OS (Pico SDK)
#ifndef CFG_TUSB_MCU
#define CFG_TUSB_MCU OPT_MCU_RP2040
#endif

#ifndef CFG_TUSB_OS
#define CFG_TUSB_OS OPT_OS_PICO
#endif

// Mode Debug (0 = désactivé, 1-3 = détails)
#ifndef CFG_TUSB_DEBUG
#define CFG_TUSB_DEBUG 0
#endif

// Configuration du port USB
#ifndef BOARD_TUD_RHPORT
#define BOARD_TUD_RHPORT 0
#endif

#ifndef BOARD_TUD_MAX_SPEED
#define BOARD_TUD_MAX_SPEED OPT_MODE_FULL_SPEED
#endif

#define CFG_TUSB_RHPORT0_MODE (OPT_MODE_DEVICE | BOARD_TUD_MAX_SPEED)
#define CFG_TUD_ENABLED 1

// Taille de l'endpoint 0
#ifndef CFG_TUD_ENDPOINT0_SIZE
#define CFG_TUD_ENDPOINT0_SIZE 64
#endif

//--------------------------------------------------------------------
// DEVICE CONFIGURATION
//--------------------------------------------------------------------

// ✅ MSC activé (Mass Storage Class)
#define CFG_TUD_MSC           1
#define CFG_TUD_CDC           0
#define CFG_TUD_HID           0
#define CFG_TUD_MIDI          0
#define CFG_TUD_VENDOR        0

//--------------------------------------------------------------------
// MSC CONFIGURATION
//--------------------------------------------------------------------

// Nombre de LUN (Logical Units) - 1 seul disque ISO
#define CFG_TUD_MSC_MAXLUN    1

// 🔥 IMPORTANT : Taille du buffer - Doit être un multiple de 512
// Augmenté à 4096 pour de meilleures performances lors de lecture ISO
#define CFG_TUD_MSC_EP_BUFSIZE 4096

//--------------------------------------------------------------------
// CONFIGURATION AVANCÉE POUR ISO + UPLOAD
//--------------------------------------------------------------------

// Délai d'inactivité USB (en ms)
#define CFG_TUSB_TASK_QUEUE_SZ 16

// Buffer pour les contrôles endpoint (IMPORTANT pour big files)
#define CFG_TUD_ENDPOINT0_SIZE 64

// Timeout pour les transferts (5 secondes)
#define CFG_TUSB_TIMEOUT_POLL_INTERVAL 5000

// Limite de puissance en mA (ramené à 500 pour compatibilité)
#define CFG_TUD_BUS_POWERED_MAX_POWER 500

//--------------------------------------------------------------------
// OPTIMIZE POUR PERFORMANCES
//--------------------------------------------------------------------

// Désactiver les logs de debug (gain de RAM)
#define CFG_TUSB_DEBUG 0

// Utiliser DMA si disponible (RP2040 le support)
#define CFG_TUD_MSC_DMA_EN 1

//--------------------------------------------------------------------
// CONFIGURATION CHAÎNE USB
//--------------------------------------------------------------------

// Vendor ID (Raspberry Pi)
#define CFG_TUD_VENDOR_ID 0x2E8A

// Product ID (Pico = 0x0005)
#define CFG_TUD_PRODUCT_ID 0x0005

// Version USB (BCD)
#define CFG_TUD_USB_VERSION 0x0200

//--------------------------------------------------------------------
// DESCRIPTEURS CHAÎNE
//--------------------------------------------------------------------

#define CFG_TUSB_MANUFACTURER_STRING "Pico USB Module"
#define CFG_TUSB_PRODUCT_STRING      "GOTEK ISO Storage v2"
#define CFG_TUSB_SERIAL_NUMBER_STR   "PicoW-ISO-001"

//--------------------------------------------------------------------
// GESTION ERREUR ET ROBUSTESSE
//--------------------------------------------------------------------

// Activer la gestion des erreurs critiques
#define CFG_TUSB_OS_TASK_PRIO 0

// Nombre maximum de périodes d'attente (polling)
#define CFG_TUSB_XFER_PER_FRAME 8

#ifdef __cplusplus
}
#endif

#endif /* _TUSB_CONFIG_H_ */