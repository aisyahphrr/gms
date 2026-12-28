#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GMS_BUF_MAGIC 0x474D5331u /* "GMS1" */

/* Perilaku saat kapasitas penyimpanan offline penuh */
typedef enum {
    GMS_BUF_MODE_STOP = 0,      /* Default: berhenti menyimpan saat penuh */
    GMS_BUF_MODE_OVERWRITE = 1  /* FIFO ring buffer: timpa data paling lama */
} gms_buf_full_mode_t;

/* Default sementara sesuai arahan: STOP saat penuh */
#define GMS_BUF_DEFAULT_MODE GMS_BUF_MODE_STOP

/*
 * Format biner kompak tepat 64 byte per record telemetri.
 * Saat koneksi pulih, record ini dikonversi kembali ke payload JSON Mastify.
 */
typedef struct __attribute__((packed)) {
    uint32_t magic;            /* GMS_BUF_MAGIC */
    uint32_t seq;              /* Nomor urut monotonik untuk pemulihan boot */
    int64_t  ts_ms;            /* Unix timestamp (ms) */
    float    ai_ma[3];         /* Arus mA: [0]=Suhu(ai2), [1]=Solar(ai3), [2]=Oli(ai1) */
    float    scaled[3];        /* Nilai rekayasa: [0]=C, [1]=%, [2]=bar */
    uint8_t  ai_st[3];         /* 0=OK, 1=FAULT_LOW, 2=FAULT_HIGH, 3=ADC_ERR */
    uint8_t  alarm[3];         /* Kode alarm per kanal */
    uint8_t  ewig_ok;          /* 1=Modbus EWIG valid, 0=tidak */
    uint8_t  flags;            /* Bit flags cadangan */
    uint32_t uptime_s;         /* Uptime perangkat saat pencatatan */
    uint32_t reserved[2];      /* Cadangan / padding (8 byte) */
    uint32_t crc32;            /* CRC32 dari 60 byte pertama */
} gms_buf_record_t;

_Static_assert(sizeof(gms_buf_record_t) == 64, "gms_buf_record_t must be exactly 64 bytes");

esp_err_t gms_buffer_init(void);
void      gms_buffer_set_overwrite(bool overwrite);
bool      gms_buffer_get_overwrite(void);
bool      gms_buffer_push(gms_buf_record_t *rec);
bool      gms_buffer_pop(gms_buf_record_t *out);
uint32_t  gms_buffer_count(void);
uint32_t  gms_buffer_capacity(void);
esp_err_t gms_buffer_clear(void);

#ifdef __cplusplus
}
#endif
