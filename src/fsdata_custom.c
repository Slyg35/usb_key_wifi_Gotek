#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

#define FLASH_OFFSET (1024*1024) // 1 Mo après le firmware
#define FLASH_SIZE   (1024*1024) // 1 Mo pour fichiers uploadés
#define BLOCK_SIZE   512

// HTML embarqué
static const char index_html[] =
"<!DOCTYPE html>\n"
"<html>\n"
"<head>\n"
"  <title>Upload FAT32</title>\n"
"</head>\n"
"<body>\n"
"  <h1>Upload un fichier FAT32</h1>\n"
"  <form action=\"/upload\" method=\"POST\" enctype=\"multipart/form-data\">\n"
"    <input type=\"file\" name=\"file\">\n"
"    <input type=\"submit\" value=\"Upload\">\n"
"  </form>\n"
"</body>\n"
"</html>\n";

// Écriture bloc par bloc dans la flash
bool write_flash_block(uint32_t offset, const uint8_t *data, size_t len) {
    if (offset + len > FLASH_SIZE) return false;
    uint32_t ints = save_and_disable_interrupts();
    flash_range_erase(FLASH_OFFSET + offset, len);
    flash_range_program(FLASH_OFFSET + offset, data, len);
    restore_interrupts(ints);
    return true;
}

// ----- Simulate GET request -----
// Retourne le pointeur vers les données et la taille
const char* get_file(const char* uri, int* len) {
    if (strcmp(uri, "/") == 0) {
        *len = strlen(index_html);
        return index_html;
    }
    return NULL;
}

// ----- Simulate POST request -----
// Écriture dans la flash
bool handle_post(const char* uri, const uint8_t* data, int len) {
    if (strcmp(uri, "/upload") == 0) {
        for (int i = 0; i < len; i += BLOCK_SIZE) {
            int wlen = (i + BLOCK_SIZE <= len) ? BLOCK_SIZE : (len - i);
            if (!write_flash_block(i, data + i, wlen)) return false;
        }
        return true;
    }
    return false;
}
