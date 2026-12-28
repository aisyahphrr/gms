#include "gms_buffer.h"
#include <string.h>
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "GMS_BUF";

#define GMS_BUF_SECTOR_SIZE        4096u
#define GMS_BUF_RECORDS_PER_SECTOR (GMS_BUF_SECTOR_SIZE / sizeof(gms_buf_record_t)) /* 64 */

static const esp_partition_t *s_part = NULL;
static SemaphoreHandle_t s_mux = NULL;

static uint32_t s_capacity = 0;
static uint32_t s_head = 0;
static uint32_t s_tail = 0;
static uint32_t s_count = 0;
static uint32_t s_next_seq = 1;
static bool s_overwrite = (GMS_BUF_DEFAULT_MODE == GMS_BUF_MODE_OVERWRITE);
static bool s_full_logged = false;

static uint32_t calc_crc(const gms_buf_record_t *r)
{
    return esp_rom_crc32_le(0, (const uint8_t *)r, offsetof(gms_buf_record_t, crc32));
}

static bool record_valid(const gms_buf_record_t *r)
{
    return r && r->magic == GMS_BUF_MAGIC && r->crc32 == calc_crc(r);
}

static esp_err_t read_slot(uint32_t idx, gms_buf_record_t *out)
{
    return esp_partition_read(s_part, idx * sizeof(gms_buf_record_t), out, sizeof(*out));
}

esp_err_t gms_buffer_init(void)
{
    if (!s_mux) {
        s_mux = xSemaphoreCreateMutex();
        if (!s_mux) return ESP_ERR_NO_MEM;
    }

    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                      ESP_PARTITION_SUBTYPE_DATA_SPIFFS,
                                      "storage");
    if (!s_part) {
        ESP_LOGE(TAG, "Partisi 'storage' tidak ditemukan");
        return ESP_ERR_NOT_FOUND;
    }

    uint32_t total_sectors = s_part->size / GMS_BUF_SECTOR_SIZE;
    s_capacity = total_sectors * GMS_BUF_RECORDS_PER_SECTOR;

    /* Pemulihan ring buffer berdasarkan nomor urut monotonik (seq) */
    uint32_t min_seq = UINT32_MAX;
    uint32_t max_seq = 0;
    uint32_t min_idx = 0;
    uint32_t max_idx = 0;
    uint32_t valid_count = 0;

    uint8_t sector_buf[GMS_BUF_SECTOR_SIZE];
    for (uint32_t sec = 0; sec < total_sectors; ++sec) {
        if (esp_partition_read(s_part, sec * GMS_BUF_SECTOR_SIZE, sector_buf, GMS_BUF_SECTOR_SIZE) != ESP_OK) {
            continue;
        }
        for (uint32_t off = 0; off < GMS_BUF_RECORDS_PER_SECTOR; ++off) {
            const gms_buf_record_t *rec = (const gms_buf_record_t *)(sector_buf + off * sizeof(gms_buf_record_t));
            if (record_valid(rec)) {
                uint32_t idx = sec * GMS_BUF_RECORDS_PER_SECTOR + off;
                valid_count++;
                if (rec->seq < min_seq) {
                    min_seq = rec->seq;
                    min_idx = idx;
                }
                if (rec->seq > max_seq) {
                    max_seq = rec->seq;
                    max_idx = idx;
                }
            }
        }
    }

    xSemaphoreTake(s_mux, portMAX_DELAY);
    if (valid_count > 0) {
        s_tail = min_idx;
        s_head = (max_idx + 1u) % s_capacity;
        s_count = valid_count;
        s_next_seq = max_seq + 1u;
    } else {
        s_tail = 0;
        s_head = 0;
        s_count = 0;
        s_next_seq = 1u;
    }
    xSemaphoreGive(s_mux);

    ESP_LOGI(TAG, "Ring buffer siap: %u/%u record (64B/rec, mode=%s, partisi=%u KB)",
             (unsigned)s_count, (unsigned)s_capacity,
             s_overwrite ? "OVERWRITE" : "STOP",
             (unsigned)(s_part->size / 1024u));
    return ESP_OK;
}

void gms_buffer_set_overwrite(bool overwrite)
{
    if (!s_mux) return;
    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_overwrite = overwrite;
    s_full_logged = false;
    xSemaphoreGive(s_mux);
    ESP_LOGI(TAG, "Mode buffer penuh diubah ke: %s", overwrite ? "OVERWRITE" : "STOP");
}

bool gms_buffer_get_overwrite(void)
{
    if (!s_mux) return (GMS_BUF_DEFAULT_MODE == GMS_BUF_MODE_OVERWRITE);
    xSemaphoreTake(s_mux, portMAX_DELAY);
    bool val = s_overwrite;
    xSemaphoreGive(s_mux);
    return val;
}

bool gms_buffer_push(gms_buf_record_t *rec)
{
    if (!s_part || !s_mux || !rec || s_capacity == 0) return false;

    xSemaphoreTake(s_mux, portMAX_DELAY);

    if (s_count >= s_capacity) {
        if (!s_overwrite) {
            if (!s_full_logged) {
                ESP_LOGW(TAG, "Buffer penuh (%u/%u), mode=STOP -> data baru tidak disimpan",
                         (unsigned)s_count, (unsigned)s_capacity);
                s_full_logged = true;
            }
            xSemaphoreGive(s_mux);
            return false;
        }
    }

    uint32_t sector_offset = s_head % GMS_BUF_RECORDS_PER_SECTOR;
    if (sector_offset == 0) {
        uint32_t sector_addr = s_head * sizeof(gms_buf_record_t);
        if (s_count >= s_capacity && s_overwrite) {
            /* Hapus satu sektor lama (64 record tertua) saat mulai menulis ulang sektor */
            uint32_t dropped = GMS_BUF_RECORDS_PER_SECTOR;
            if (dropped > s_count) dropped = s_count;
            s_tail = (s_tail + dropped) % s_capacity;
            s_count -= dropped;
        }
        esp_err_t err = esp_partition_erase_range(s_part, sector_addr, GMS_BUF_SECTOR_SIZE);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Gagal hapus sektor 0x%x: %s", (unsigned)sector_addr, esp_err_to_name(err));
            xSemaphoreGive(s_mux);
            return false;
        }
    }

    rec->magic = GMS_BUF_MAGIC;
    rec->seq = s_next_seq++;
    rec->crc32 = calc_crc(rec);

    esp_err_t err = esp_partition_write(s_part, s_head * sizeof(gms_buf_record_t), rec, sizeof(*rec));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Gagal tulis record ke slot %u: %s", (unsigned)s_head, esp_err_to_name(err));
        xSemaphoreGive(s_mux);
        return false;
    }

    s_head = (s_head + 1u) % s_capacity;
    if (s_count < s_capacity) {
        s_count++;
    }
    s_full_logged = false;

    xSemaphoreGive(s_mux);
    return true;
}

bool gms_buffer_pop(gms_buf_record_t *out)
{
    if (!s_part || !s_mux || !out || s_capacity == 0) return false;

    xSemaphoreTake(s_mux, portMAX_DELAY);
    while (s_count > 0) {
        gms_buf_record_t tmp;
        esp_err_t err = read_slot(s_tail, &tmp);
        s_tail = (s_tail + 1u) % s_capacity;
        s_count--;
        if (err == ESP_OK && record_valid(&tmp)) {
            *out = tmp;
            s_full_logged = false;
            xSemaphoreGive(s_mux);
            return true;
        }
    }
    xSemaphoreGive(s_mux);
    return false;
}

uint32_t gms_buffer_count(void)
{
    if (!s_mux) return 0;
    xSemaphoreTake(s_mux, portMAX_DELAY);
    uint32_t c = s_count;
    xSemaphoreGive(s_mux);
    return c;
}

uint32_t gms_buffer_capacity(void)
{
    return s_capacity;
}

esp_err_t gms_buffer_clear(void)
{
    if (!s_part || !s_mux) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_mux, portMAX_DELAY);
    esp_err_t err = esp_partition_erase_range(s_part, 0, s_part->size);
    if (err == ESP_OK) {
        s_head = 0;
        s_tail = 0;
        s_count = 0;
        s_next_seq = 1u;
        s_full_logged = false;
    }
    xSemaphoreGive(s_mux);
    return err;
}
