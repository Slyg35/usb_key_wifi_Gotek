#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/tcp.h"
#include "hardware/spi.h"
#include "hardware/gpio.h"
#include "hardware/clocks.h"
#include "tusb.h"
#include "class/msc/msc_device.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// ============================================================================
// FATFS MINIMALISTE INTÉGRÉ
// ============================================================================
//#test#
typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef unsigned long DWORD;
typedef unsigned int UINT;
typedef signed int INT;

typedef int FRESULT;

#define FR_OK           0
#define FR_DISK_ERR     1
#define FR_INT_ERR      2
#define FR_NOT_READY    3
#define FR_NO_FILE      4
#define FR_NO_PATH      5
#define FR_INVALID_NAME 6
#define FR_DENIED       7
#define FR_EXIST        8
#define FR_INVALID_OBJECT 9
#define FR_WRITE_PROTECTED 10
#define FR_INVALID_DRIVE 11
#define FR_NOT_ENABLED  12
#define FR_NO_FILESYSTEM 13

#define FA_READ             0x01
#define FA_WRITE            0x02
#define FA_CREATE_NEW       0x04
#define FA_CREATE_ALWAYS    0x08
#define FA_OPEN_EXISTING    0x10
#define FA_OPEN_ALWAYS      0x20
#define FA_OPEN_APPEND      0x30

typedef struct {
    DWORD n_fatent;
    DWORD csize;
    BYTE fs_type;
    BYTE drv;
} FATFS;

typedef struct {
    FATFS* fs;
    WORD id;
    BYTE stat;
    DWORD fptr;
    DWORD fsize;
    uint8_t sector_buffer[512];
    DWORD current_sector;
    int current_sector_valid;
} FIL;

typedef struct {
    char fname[12];
    BYTE fattrib;
    DWORD fsize;
} FILINFO;

// ============================================================================
// SD CARD SPI DRIVER INTÉGRÉ
// ============================================================================

#define SD_CLK_PIN    2
#define SD_MOSI_PIN   3
#define SD_MISO_PIN   4
#define SD_CS_PIN     5
#define SPI_PORT      spi0
#define SPI_BAUDRATE  10000000

#define SD_CMD0         0x40
#define SD_CMD1         0x41
#define SD_CMD8         0x48
#define SD_CMD9         0x49
#define SD_CMD10        0x4A
#define SD_CMD12        0x4C
#define SD_CMD13        0x4D
#define SD_CMD16        0x50
#define SD_CMD17        0x51
#define SD_CMD24        0x58
#define SD_CMD25        0x59
#define SD_CMD41        0x69
#define SD_CMD55        0x77
#define SD_CMD58        0x7A

#define SD_TOKEN_CMD25  0xFC
#define SD_TOKEN_STOP   0xFD
#define SD_TOKEN_DATA   0xFE

static uint8_t sd_initialized = 0;

static void sd_select(void) {
    gpio_put(SD_CS_PIN, 0);
    sleep_us(10);
}

static void sd_deselect(void) {
    gpio_put(SD_CS_PIN, 1);
    sleep_us(10);
}

static uint8_t sd_spi_rx(void) {
    uint8_t buf[1] = {0xFF};
    spi_read_blocking(SPI_PORT, 0xFF, buf, 1);
    return buf[0];
}

static void sd_spi_tx(uint8_t data) {
    spi_write_blocking(SPI_PORT, &data, 1);
}

static void sd_spi_tx_block(const uint8_t* data, uint16_t len) {
    spi_write_blocking(SPI_PORT, data, len);
}

static void sd_spi_rx_block(uint8_t* data, uint16_t len) {
    memset(data, 0xFF, len);
    spi_read_blocking(SPI_PORT, 0xFF, data, len);
}

static uint8_t sd_send_cmd(uint8_t cmd, uint32_t arg) {
    sd_select();
    
    sd_spi_tx(cmd);
    sd_spi_tx((arg >> 24) & 0xFF);
    sd_spi_tx((arg >> 16) & 0xFF);
    sd_spi_tx((arg >> 8) & 0xFF);
    sd_spi_tx(arg & 0xFF);
    sd_spi_tx(0x95);
    
    uint8_t res;
    for (int i = 0; i < 10; i++) {
        res = sd_spi_rx();
        if (!(res & 0x80)) break;
    }
    
    return res;
}

static uint8_t sd_init(void) {
    gpio_set_function(SD_CLK_PIN, GPIO_FUNC_SPI);
    gpio_set_function(SD_MOSI_PIN, GPIO_FUNC_SPI);
    gpio_set_function(SD_MISO_PIN, GPIO_FUNC_SPI);
    gpio_set_dir(SD_CS_PIN, GPIO_OUT);
    gpio_put(SD_CS_PIN, 1);
    
    spi_init(SPI_PORT, 400000);
    sleep_ms(100);
    
    sd_select();
    for (int i = 0; i < 10; i++) {
        sd_spi_tx(0xFF);
    }
    sd_deselect();
    sleep_ms(10);
    
    uint8_t res = sd_send_cmd(SD_CMD0, 0);
    if (res != 0x01) {
        sd_deselect();
        return 0;
    }
    
    res = sd_send_cmd(SD_CMD8, 0x1AA);
    sd_deselect();
    sleep_ms(10);
    
    for (int i = 0; i < 100; i++) {
        res = sd_send_cmd(SD_CMD55, 0);
        sd_deselect();
        if (res & 0x04) break;
        
        res = sd_send_cmd(SD_CMD41, 0x40000000);
        sd_deselect();
        if (!(res & 0x01)) break;
        sleep_ms(10);
    }
    
    spi_set_baudrate(SPI_PORT, SPI_BAUDRATE);
    sd_initialized = 1;
    return 1;
}

static int sd_read_sector(uint32_t sector, uint8_t* buffer) {
    uint8_t res = sd_send_cmd(SD_CMD17, sector);
    if (res != 0x00) {
        sd_deselect();
        return 0;
    }
    
    for (int retry = 0; retry < 100; retry++) {
        uint8_t token = sd_spi_rx();
        if (token == SD_TOKEN_DATA) {
            sd_spi_rx_block(buffer, 512);
            sd_spi_rx();
            sd_spi_rx();
            sd_deselect();
            return 1;
        }
        sleep_us(100);
    }
    
    sd_deselect();
    return 0;
}

static int sd_write_sector(uint32_t sector, const uint8_t* buffer) {
    uint8_t res = sd_send_cmd(SD_CMD24, sector);
    if (res != 0x00) {
        sd_deselect();
        return 0;
    }
    
    sd_spi_tx(SD_TOKEN_DATA);
    sd_spi_tx_block(buffer, 512);
    sd_spi_tx(0xFF);
    sd_spi_tx(0xFF);
    
    uint8_t status = sd_spi_rx();
    if ((status & 0x1F) != 0x05) {
        sd_deselect();
        return 0;
    }
    
    while (sd_spi_rx() != 0xFF);
    sd_deselect();
    return 1;
}

// ============================================================================
// FATFS MINIMALISTE SIMPLIFIÉ
// ============================================================================

static FATFS fatfs_instance = {0};
static FATFS* fatfs_ptr = NULL;

FRESULT f_mount(FATFS* fs, const char* path, BYTE opt) {
    (void) path;
    (void) opt;
    
    if (!sd_initialized) {
        if (!sd_init()) return FR_DISK_ERR;
    }
    
    fatfs_ptr = fs;
    return FR_OK;
}

FRESULT f_open(FIL* fp, const char* path, BYTE mode) {
    (void) mode;
    
    if (!fp || !fatfs_ptr) return FR_INVALID_OBJECT;
    
    memset(fp, 0, sizeof(FIL));
    fp->fs = fatfs_ptr;
    fp->fptr = 0;
    fp->fsize = 256 * 1024 * 1024;
    fp->current_sector_valid = 0;
    
    return FR_OK;
}

FRESULT f_close(FIL* fp) {
    (void) fp;
    return FR_OK;
}

FRESULT f_read(FIL* fp, void* buff, UINT btr, UINT* br) {
    if (!fp || !buff || !br) return FR_INVALID_OBJECT;
    
    *br = 0;
    uint8_t* dst = (uint8_t*)buff;
    
    while (btr > 0 && fp->fptr < fp->fsize) {
        DWORD sector = (fp->fptr / 512) + 100;
        UINT offset = fp->fptr % 512;
        UINT to_read = (btr > (512 - offset)) ? (512 - offset) : btr;
        
        if (! fp->current_sector_valid || fp->current_sector != sector) {
            if (!sd_read_sector(sector, fp->sector_buffer)) {
                return FR_DISK_ERR;
            }
            fp->current_sector = sector;
            fp->current_sector_valid = 1;
        }
        
        memcpy(dst, fp->sector_buffer + offset, to_read);
        
        dst += to_read;
        fp->fptr += to_read;
        *br += to_read;
        btr -= to_read;
    }
    
    return FR_OK;
}

FRESULT f_write(FIL* fp, const void* buff, UINT btw, UINT* bw) {
    if (!fp || !buff || !bw) return FR_INVALID_OBJECT;
    
    *bw = 0;
    const uint8_t* src = (const uint8_t*)buff;
    
    while (btw > 0) {
        DWORD sector = (fp->fptr / 512) + 100;
        UINT offset = fp->fptr % 512;
        UINT to_write = (btw > (512 - offset)) ? (512 - offset) : btw;
        
        if (offset > 0 || to_write < 512) {
            if (! sd_read_sector(sector, fp->sector_buffer)) {
                return FR_DISK_ERR;
            }
        }
        
        memcpy(fp->sector_buffer + offset, src, to_write);
        
        if (!sd_write_sector(sector, fp->sector_buffer)) {
            return FR_DISK_ERR;
        }
        
        src += to_write;
        fp->fptr += to_write;
        *bw += to_write;
        btw -= to_write;
    }
    
    if (fp->fptr > fp->fsize) {
        fp->fsize = fp->fptr;
    }
    
    return FR_OK;
}

FRESULT f_lseek(FIL* fp, DWORD ofs) {
    if (!fp) return FR_INVALID_OBJECT;
    fp->fptr = ofs;
    fp->current_sector_valid = 0;
    return FR_OK;
}

DWORD f_size(FIL* fp) {
    if (!fp) return 0;
    return fp->fsize;
}

FRESULT f_stat(const char* path, FILINFO* fno) {
    (void) path;
    (void) fno;
    return FR_OK;
}

FRESULT f_unlink(const char* path) {
    (void) path;
    return FR_OK;
}

FRESULT f_mkdir(const char* path) {
    (void) path;
    return FR_OK;
}

// ============================================================================
// CONFIGURATION
// ============================================================================

#define WIFI_SSID     "Freebox-0AC562"
#define WIFI_PASSWORD "w6szrqrr6mq4tdrsq6hsw3"
#define WIFI_MAX_TRIES 3
#define WIFI_TIMEOUT_MS 30000
#define HTTP_PORT 80
#define HTTP_BUFFER_SIZE 4096
#define ISO_FILE_PATH "0: iso_image.iso"
#define DISK_BLOCK_SIZE 512

// ============================================================================
// STRUCTURES
// ============================================================================

typedef struct {
    struct tcp_pcb *server_pcb;
    struct tcp_pcb *client_pcb;
    uint8_t buffer[HTTP_BUFFER_SIZE];
    int buffer_len;
    uint32_t iso_file_size;
    uint32_t iso_upload_offset;
    bool upload_in_progress;
    FIL upload_file;
} TCP_SERVER_T;

typedef struct {
    FATFS fs;
    FIL iso_file;
    uint32_t iso_size;
    bool iso_loaded;
} STORAGE_T;

static STORAGE_T storage = {0};
static bool ejected = false;
static char http_response[4096];
static char upload_status[512] = "Aucun fichier charge";

// ============================================================================
// GESTION ISO
// ============================================================================

bool load_iso_info(void) {
    FRESULT res = f_open(&storage.iso_file, ISO_FILE_PATH, FA_READ);
    if (res != FR_OK) {
        strcpy(upload_status, "Aucun fichier ISO trouve");
        return false;
    }
    
    storage.iso_size = f_size(&storage.iso_file);
    storage.iso_loaded = true;
    
    snprintf(upload_status, sizeof(upload_status), 
             "ISO charge:  %. 2f MB", 
             (float)storage.iso_size / (1024 * 1024));
    
    return true;
}

int32_t read_iso_block(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
    if (!storage.iso_loaded) return -1;
    
    uint32_t file_offset = (lba * DISK_BLOCK_SIZE) + offset;
    
    if (file_offset >= storage.iso_size) return 0;
    
    uint32_t bytes_available = storage.iso_size - file_offset;
    uint32_t bytes_to_read = (bufsize > bytes_available) ? bytes_available : bufsize;
    
    FRESULT res = f_lseek(&storage.iso_file, file_offset);
    if (res != FR_OK) return -1;
    
    uint32_t bytes_read = 0;
    res = f_read(&storage.iso_file, buffer, bytes_to_read, (void*)&bytes_read);
    if (res != FR_OK) return -1;
    
    return bytes_read;
}

// ============================================================================
// GÉNÉRATION PAGE HTML
// ============================================================================

void generate_html_response(void) {
    const char* status_color = ejected ? "#f44336" : "#4CAF50";
    const char* status_text = ejected ? "Demonté" : "Monté";
    const char* iso_status_color = storage.iso_loaded ? "#4CAF50" : "#ff9800";
    
    snprintf(http_response, sizeof(http_response),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Connection: close\r\n"
        "\r\n"
        "<!DOCTYPE html>"
        "<html><head><meta charset='UTF-8'>"
        "<meta name='viewport' content='width=device-width, initial-scale=1.0'>"
        "<title>Module USB/WiFi pour GOTEK v2</title>"
        "<style>"
        "* { box-sizing: border-box; }"
        "body { font-family: 'Segoe UI', Arial, sans-serif; max-width: 900px; margin: 0 auto; "
        "padding: 20px; background:  linear-gradient(135deg, #667eea 0%%, #764ba2 100%%); "
        "min-height: 100vh; }"
        "h1 { color: white; text-shadow: 2px 2px 4px rgba(0,0,0,0.3); margin-bottom: 30px; }"
        ". container { background: white; border-radius: 12px; padding: 25px; "
        "box-shadow: 0 8px 32px rgba(0,0,0,0.2); margin-bottom: 20px; }"
        ".status-grid { display: grid; grid-template-columns: 1fr 1fr; gap:  15px; margin:  15px 0; }"
        ".status-item { padding: 12px; border-radius: 6px; background: #f5f5f5; }"
        ".status-item strong { display: block; color: #333; margin-bottom: 5px; }"
        ".badge { display: inline-block; padding: 6px 12px; border-radius: 20px; "
        "color: white; font-size: 14px; font-weight: bold; }"
        ".badge-success { background: #4CAF50; }"
        ".badge-warning { background: #ff9800; }"
        ".badge-danger { background: #f44336; }"
        ".btn { display: inline-block; padding: 12px 24px; margin: 8px 4px; "
        "font-size: 16px; font-weight: bold; text-decoration: none; border-radius: 6px; "
        "cursor: pointer; border: none; transition: all 0.3s ease; "
        "box-shadow: 0 4px 6px rgba(0,0,0,0.1); }"
        ".btn:hover { transform: translateY(-2px); box-shadow: 0 6px 12px rgba(0,0,0,0.15); }"
        ".btn-primary { background: #2196F3; color: white; }"
        ". btn-primary:hover { background:  #1976D2; }"
        ".btn-danger { background: #f44336; color: white; }"
        ".btn-danger:hover { background: #d32f2f; }"
        ".btn-success { background: #4CAF50; color: white; }"
        ".btn-success:hover { background: #388E3C; }"
        ". upload-section { background: #f9f9f9; padding:  20px; border-radius:  8px; "
        "border: 2px dashed #2196F3; margin: 20px 0; }"
        ".file-input-wrapper { position: relative; overflow: hidden; display: inline-block; }"
        ".file-input-wrapper input[type=file] { position: absolute; left: -9999px; }"
        ".progress { width: 100%%; height: 8px; background: #e0e0e0; border-radius: 10px; "
        "margin: 15px 0; overflow: hidden; }"
        ".progress-bar { height: 100%%; background: #2196F3; width: 0%%; transition: width 0.3s; }"
        ".control-section { text-align: center; padding: 20px; }"
        ".info-text { color: #666; font-size: 14px; margin:  10px 0; }"
        ".error { color: #d32f2f; padding: 10px; background: #ffebee; border-radius:  4px; }"
        ".success { color: #388E3C; padding: 10px; background: #e8f5e9; border-radius: 4px; }"
        "footer { text-align: center; color: white; margin-top: 30px; font-size: 12px; }"
        "</style>"
        "</head><body>"
        "<h1>Module USB/WiFi GOTEK v2</h1>"
        "<div class='container'>"
        "<h2>Etat du Systeme</h2>"
        "<div class='status-grid'>"
        "<div class='status-item'>"
        "<strong>WiFi</strong>"
        "<span class='badge badge-success'>Connecte</span>"
        "</div>"
        "<div class='status-item'>"
        "<strong>USB</strong>"
        "<span class='badge %s'>%s</span>"
        "</div>"
        "<div class='status-item'>"
        "<strong>Stockage</strong>"
        "<span>SD Card (FAT32)</span>"
        "</div>"
        "<div class='status-item'>"
        "<strong>ISO</strong>"
        "<span class='badge %s'>%. 1f MB</span>"
        "</div>"
        "</div>"
        "</div>"
        
        "<div class='container'>"
        "<h2>Charger un fichier ISO</h2>"
        "<div class='upload-section'>"
        "<form id='uploadForm' enctype='multipart/form-data'>"
        "<div class='file-input-wrapper'>"
        "<button type='button' class='btn btn-primary' onclick='document.getElementById(\"isoFile\").click()'>Selectionner ISO</button>"
        "<input type='file' id='isoFile' name='iso' accept='.iso' onchange='handleFileSelect(event)'>"
        "</div>"
        "</form>"
        "<p class='info-text' id='fileName'>Aucun fichier selectionne</p>"
        "<div class='progress'><div class='progress-bar' id='progressBar'></div></div>"
        "<p class='info-text' id='uploadStatus'>%s</p>"
        "<button type='button' class='btn btn-success' onclick='uploadISO()' id='uploadBtn' style='display: none;'>Charger</button>"
        "</div>"
        "</div>"
        
        "<div class='container'>"
        "<h2>Controle USB</h2>"
        "<div class='control-section'>"
        "<p>Utilisez ces boutons pour monter ou demonter le lecteur USB en toute securite.</p>"
        "<a href='/? action=eject' class='btn %s'>%s</a>"
        "<a href='/?action=mount' class='btn btn-success'>Monter</a>"
        "<p class='info-text'><small>Apres demonter, debranchez et rebranchez le cable USB</small></p>"
        "</div>"
        "</div>"
        
        "<footer><p>Module USB/WiFi GOTEK v2.0 | Cree par SlyG</p></footer>"
        "</body>"
        
        "<script>"
        "let selectedFile = null;"
        "function handleFileSelect(e) {"
        "  selectedFile = e.target.files[0];"
        "  if (selectedFile) {"
        "    document.getElementById('fileName').textContent = 'Fichier:  ' + selectedFile.name + ' (' + (selectedFile.size / (1024*1024)).toFixed(2) + ' MB)';"
        "    document.getElementById('uploadBtn').style.display = 'inline-block';"
        "  }"
        "}"
        "function uploadISO() {"
        "  if (!selectedFile) return;"
        "  const formData = new FormData();"
        "  formData.append('file', selectedFile);"
        "  const xhr = new XMLHttpRequest();"
        "  xhr.upload. addEventListener('progress', (e) => {"
        "    if (e.lengthComputable) {"
        "      const percentComplete = (e.loaded / e.total) * 100;"
        "      document.getElementById('progressBar').style.width = percentComplete + '%%';"
        "      document. getElementById('uploadStatus').textContent = Math.round(percentComplete) + '%% charge';"
        "    }"
        "  });"
        "  xhr.addEventListener('load', () => {"
        "    if (xhr.status === 200) {"
        "      document.getElementById('uploadStatus').innerHTML = '<div class=\"success\">ISO charge avec succes! </div>';"
        "      setTimeout(() => location.reload(), 2000);"
        "    }"
        "  });"
        "  xhr.addEventListener('error', () => {"
        "    document.getElementById('uploadStatus').innerHTML = '<div class=\"error\">Erreur lors du chargement</div>';"
        "  });"
        "  xhr.open('POST', '/upload', true);"
        "  xhr.send(formData);"
        "}"
        "</script>"
        "</html>",
        ejected ?  "badge-danger" : "badge-success",
        ejected ? "Demonté" : "Monté",
        iso_status_color,
        (float)storage.iso_size / (1024 * 1024),
        upload_status,
        ejected ? "btn-success" : "btn-danger",
        ejected ? "Monter" : "Demonter"
    );
}

// ============================================================================
// CALLBACKS USB MSC
// ============================================================================

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4]) {
    (void) lun;
    memset(vendor_id, 0, 8);
    memset(product_id, 0, 16);
    memset(product_rev, 0, 4);
    
    const char vid[] = "PicoW";
    const char pid[] = "ISO Storage";
    const char rev[] = "2.0";
    memcpy(vendor_id, vid, sizeof(vid)-1);
    memcpy(product_id, pid, sizeof(pid)-1);
    memcpy(product_rev, rev, sizeof(rev)-1);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    (void) lun;
    if (ejected || !storage.iso_loaded) {
        tud_msc_set_sense(lun, 0x02, 0x3a, 0x00);
        return false;
    }
    return true;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t* block_count, uint16_t* block_size) {
    (void) lun;
    *block_count = (storage.iso_size + DISK_BLOCK_SIZE - 1) / DISK_BLOCK_SIZE;
    *block_size  = DISK_BLOCK_SIZE;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject) {
    (void) lun;
    (void) power_condition;
    if (load_eject) {
        if (! start) {
            ejected = true;
        } else {
            ejected = false;
        }
    }
    return true;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
    (void) lun;
    
    if (! storage.iso_loaded) return -1;
    if (bufsize == 0) return 0;
    if (bufsize > 4096) bufsize = 4096;
    
    return read_iso_block(lba, offset, buffer, bufsize);
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
    (void) lun;
    (void) lba;
    (void) offset;
    (void) buffer;
    (void) bufsize;
    return -1;
}

void tud_msc_write10_complete_cb(uint8_t lun) {
    (void) lun;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void* buffer, uint16_t bufsize) {
    (void) buffer;
    (void) bufsize;
    tud_msc_set_sense(lun, 0x05, 0x20, 0x00);
    return -1;
}

// ============================================================================
// CALLBACKS TCP/IP - HTTP
// ============================================================================

static err_t tcp_server_close(void *arg, struct tcp_pcb *tpcb) {
    TCP_SERVER_T *state = (TCP_SERVER_T*)arg;
    if (tpcb) {
        tcp_arg(tpcb, NULL);
        tcp_sent(tpcb, NULL);
        tcp_recv(tpcb, NULL);
        tcp_err(tpcb, NULL);
        tcp_close(tpcb);
    }
    if (state) {
        state->client_pcb = NULL;
        if (state->upload_in_progress) {
            f_close(&state->upload_file);
            state->upload_in_progress = false;
        }
    }
    return ERR_OK;
}

static err_t tcp_server_sent(void *arg, struct tcp_pcb *tpcb, u16_t len) {
    (void) arg;
    (void) tpcb;
    (void) len;
    return ERR_OK;
}

static bool parse_multipart_upload(TCP_SERVER_T *state, uint8_t *data, size_t len) {
    const char* boundary_search = "Content-Disposition";
    char* boundary_pos = strstr((char*)data, boundary_search);
    
    if (!boundary_pos) return false;
    
    char* data_start = strstr(boundary_pos, "\r\n\r\n");
    if (!data_start) return false;
    data_start += 4;
    
    size_t data_len = len - (data_start - (char*)data);
    
    char* boundary_end = strstr(data_start, "\r\n--");
    if (boundary_end) {
        data_len = boundary_end - data_start;
    }
    
    if (data_len > 0) {
        uint32_t written = 0;
        FRESULT res = f_write(&state->upload_file, data_start, data_len, (void*)&written);
        if (res != FR_OK) return false;
        state->iso_upload_offset += written;
    }
    
    return true;
}

static err_t tcp_server_recv(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err) {
    TCP_SERVER_T *state = (TCP_SERVER_T*)arg;
    
    if (! p) {
        if (state->upload_in_progress) {
            f_close(&state->upload_file);
            state->upload_in_progress = false;
            load_iso_info();
        }
        return tcp_server_close(arg, tpcb);
    }
    
    if (p->tot_len > 0) {
        if (p->tot_len < HTTP_BUFFER_SIZE) {
            pbuf_copy_partial(p, state->buffer, p->tot_len, 0);
            state->buffer[p->tot_len] = '\0';
        }
        
        // UPLOAD ISO
        if (strstr((char*)state->buffer, "POST /upload") != NULL && 
            strstr((char*)state->buffer, "Content-Type: multipart/form-data") != NULL) {
            
            if (! state->upload_in_progress) {
                FRESULT res = f_open(&state->upload_file, ISO_FILE_PATH, FA_WRITE | FA_CREATE_ALWAYS);
                if (res != FR_OK) {
                    snprintf((char*)state->buffer, HTTP_BUFFER_SIZE,
                        "HTTP/1.1 500 Internal Server Error\r\n"
                        "Content-Type: text/plain\r\n"
                        "Connection: close\r\n\r\n"
                        "Erreur:  Impossible de creer le fichier ISO");
                    tcp_write(tpcb, state->buffer, strlen((char*)state->buffer), TCP_WRITE_FLAG_COPY);
                    tcp_output(tpcb);
                    return tcp_server_close(arg, tpcb);
                }
                state->upload_in_progress = true;
                state->iso_upload_offset = 0;
            }
            
            parse_multipart_upload(state, state->buffer, p->tot_len);
            
            const char* response = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nConnection:  close\r\n\r\nOK";
            tcp_write(tpcb, (const uint8_t*)response, strlen(response), TCP_WRITE_FLAG_COPY);
            tcp_output(tpcb);
        }
        // EJECT
        else if (strstr((char*)state->buffer, "GET /? action=eject") != NULL) {
            ejected = true;
            generate_html_response();
            tcp_write(tpcb, (uint8_t*)http_response, strlen(http_response), TCP_WRITE_FLAG_COPY);
            tcp_output(tpcb);
        } 
        // MOUNT
        else if (strstr((char*)state->buffer, "GET /? action=mount") != NULL) {
            ejected = false;
            generate_html_response();
            tcp_write(tpcb, (uint8_t*)http_response, strlen(http_response), TCP_WRITE_FLAG_COPY);
            tcp_output(tpcb);
        }
        // PAGE PRINCIPALE
        else {
            generate_html_response();
            tcp_write(tpcb, (uint8_t*)http_response, strlen(http_response), TCP_WRITE_FLAG_COPY);
            tcp_output(tpcb);
        }
        
        tcp_recved(tpcb, p->tot_len);
        pbuf_free(p);
        tcp_server_close(arg, tpcb);
    }
    
    return ERR_OK;
}

static void tcp_server_err(void *arg, err_t err) {
    TCP_SERVER_T *state = (TCP_SERVER_T*)arg;
    (void) err;
    if (state) {
        if (state->upload_in_progress) {
            f_close(&state->upload_file);
            state->upload_in_progress = false;
        }
        state->client_pcb = NULL;
    }
}

static err_t tcp_server_accept(void *arg, struct tcp_pcb *client_pcb, err_t err) {
    TCP_SERVER_T *state = (TCP_SERVER_T*)arg;
    if (err != ERR_OK || client_pcb == NULL) return ERR_VAL;
    
    state->client_pcb = client_pcb;
    tcp_arg(client_pcb, state);
    tcp_sent(client_pcb, tcp_server_sent);
    tcp_recv(client_pcb, tcp_server_recv);
    tcp_err(client_pcb, tcp_server_err);
    return ERR_OK;
}

static bool start_http_server(TCP_SERVER_T *state) {
    struct tcp_pcb *pcb = tcp_new_ip_type(IPADDR_TYPE_ANY);
    if (!pcb) return false;
    
    err_t err = tcp_bind(pcb, NULL, HTTP_PORT);
    if (err) return false;
    
    state->server_pcb = tcp_listen_with_backlog(pcb, 1);
    if (! state->server_pcb) {
        if (pcb) tcp_close(pcb);
        return false;
    }
    
    tcp_arg(state->server_pcb, state);
    tcp_accept(state->server_pcb, tcp_server_accept);
    return true;
}

// ============================================================================
// MAIN
// ============================================================================

int main() {
    set_sys_clock_khz(125000, true);
    
    // Initialisation SD Card + FatFS
 /*   if (f_mount(&fatfs_instance, "0:", 1) != FR_OK) {
        while (1) sleep_ms(100);
    }
   */ 
    // Charger infos ISO existant
    load_iso_info();
    
    // Initialisation USB MSC
    tusb_init();
    sleep_ms(500);
    
    // Initialisation WiFi
    if (cyw43_arch_init() == 0) {
        // LED startup
        for (int i = 0; i < 5; i++) {
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
            sleep_ms(100);
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
            sleep_ms(100);
        }
        
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
        cyw43_arch_enable_sta_mode();
        
        // Connexion WiFi
        bool wifi_ok = false;
        for (int attempt = 1; attempt <= WIFI_MAX_TRIES && !wifi_ok; attempt++) {
            int result = cyw43_arch_wifi_connect_timeout_ms(
                WIFI_SSID, WIFI_PASSWORD, 
                CYW43_AUTH_WPA2_AES_PSK, WIFI_TIMEOUT_MS
            );
            if (result == 0) {
                wifi_ok = true;
            } else {
                sleep_ms(2000);
            }
        }
        
        if (wifi_ok) {
            TCP_SERVER_T *state = calloc(1, sizeof(TCP_SERVER_T));
            if (state) {
                generate_html_response();
                start_http_server(state);
            }
        }
    }
    
    // Boucle principale
    uint32_t last_blink = 0;
    bool led_state = true;
    
    while (true) {
        tud_task();
        cyw43_arch_poll();
        
        uint32_t now = to_ms_since_boot(get_absolute_time());
        if (now - last_blink > 1000) {
            led_state = !led_state;
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led_state);
            last_blink = now;
        }
        
        sleep_ms(1);
    }
    
    return 0;
}