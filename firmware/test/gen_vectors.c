/*
 * Makes test vectors for the JavaScript decoder in web/sg4-logger.html.
 * It runs converter frames through the same code path as the firmware:
 *   raw ADS131M08 frame -> ads_parse_frame -> sg4_encode_data -> bytes.
 * Output: vectors.bin (the byte stream) and vectors.json (what the decoder
 * must find in it).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sg4_logic.h"

static FILE *bin, *json;
static int first = 1;

static void emit(const uint8_t *p, size_t n) { fwrite(p, 1, n, bin); }

static void sep(void) { fprintf(json, first ? "\n" : ",\n"); first = 0; }

static void data_packet(uint32_t seq, uint8_t flags, const uint8_t gcodes[4],
                        uint8_t osr_code, uint8_t nsamp, unsigned seed)
{
    int32_t s[SG4_DATA_MAX_SAMPLES][SG4_NUM_CH];
    uint8_t out[SG4_DATA_MAX_PACKET];
    srand(seed);
    for (uint8_t i = 0; i < nsamp; i++) {
        /* build a converter frame, then parse it like the firmware does */
        uint8_t frame[ADS_FRAME_BYTES];
        memset(frame, 0, sizeof frame);
        frame[0] = 0x05; frame[1] = 0x1F;
        for (int c = 0; c < 8; c++) {
            int32_t v = (rand() % 16777216) - 8388608;
            if (i == 0 && c == 0) v = 8388607;
            if (i == 0 && c == 1) v = -8388608;
            if (i == 0 && c == 2) v = -1;
            if (c == 4) v = 6657625 + (rand() % 100);     /* 2.5 V monitor */
            frame[3 + 3 * c] = (uint8_t)(v >> 16);
            frame[4 + 3 * c] = (uint8_t)(v >> 8);
            frame[5 + 3 * c] = (uint8_t)v;
        }
        uint16_t crc = sg4_crc16(frame, 27);
        frame[27] = (uint8_t)(crc >> 8); frame[28] = (uint8_t)crc;
        ads_frame_t f;
        if (!ads_parse_frame(frame, &f)) { fprintf(stderr, "self check failed\n"); exit(1); }
        for (int c = 0; c < SG4_NUM_CH; c++) s[i][c] = f.ch[c];
    }
    sg4_data_header_t h = { seq, flags, sg4_pack_gains(gcodes), osr_code };
    size_t n = sg4_encode_data(out, sizeof out, &h, s, nsamp);
    emit(out, n);

    sep();
    fprintf(json, "  {\"type\":\"data\",\"seq\":%lu,\"flags\":%u,\"osr\":%lu,"
                  "\"gains\":[%lu,%lu,%lu,%lu,%lu],\"samples\":[",
            (unsigned long)seq, flags, (unsigned long)sg4_osr_from_code(osr_code),
            (unsigned long)sg4_gain_from_code(gcodes[0]), (unsigned long)sg4_gain_from_code(gcodes[1]),
            (unsigned long)sg4_gain_from_code(gcodes[2]), (unsigned long)sg4_gain_from_code(gcodes[3]),
            (unsigned long)SG4_MON_GAIN);
    for (uint8_t i = 0; i < nsamp; i++) {
        fprintf(json, "%s[%ld,%ld,%ld,%ld,%ld]", i ? "," : "",
                (long)s[i][0], (long)s[i][1], (long)s[i][2], (long)s[i][3], (long)s[i][4]);
    }
    fprintf(json, "]}");
}

static void text_packet(const char *text)
{
    uint8_t out[SG4_TEXT_MAX + SG4_PKT_OVERHEAD];
    size_t n = sg4_encode_text(out, sizeof out, text);
    emit(out, n);
    sep();
    fprintf(json, "  {\"type\":\"text\",\"text\":\"%s\"}", text);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    char path[512];
    snprintf(path, sizeof path, "%s/vectors.bin", dir);  bin = fopen(path, "wb");
    snprintf(path, sizeof path, "%s/vectors.json", dir); json = fopen(path, "w");
    if (!bin || !json) { perror("open"); return 1; }

    const uint8_t g32[4] = { 5, 5, 5, 5 }, gmix[4] = { 3, 4, 6, 7 };
    fprintf(json, "{\"packets\":[");

    /* junk before the first packet must be skipped */
    const uint8_t junk1[] = { 0x00, 0xA5, 0x11, 0xA5, 0xA5 };
    emit(junk1, sizeof junk1);

    text_packet("ver sg4 fw=1.0.0 proto=1");
    data_packet(0, SG4_FLAG_RESTART | SG4_FLAG_EXC_ON, g32, 5, 1, 1);
    data_packet(1, SG4_FLAG_EXC_ON, g32, 5, 16, 2);
    text_packet("st fw=1.0.0 adc=ok id=0x2840 run=1 exc=1 shunt=0 fault=none osr=4096 "
                "fmod=4093750 rate_mhz=999451 meas_mhz=999452 gain=32,32,32,32 "
                "bridge=quarter,half,full,full exc_mv=2500 seq=17 crc=0 missed=0 "
                "overrun=0 usbdrop=0 resets=0 txdrop=0");

    /* a packet with a damaged byte: the decoder must drop it and count it */
    {
        long before = ftell(bin);
        data_packet(17, SG4_FLAG_EXC_ON, g32, 5, 4, 3);
        long after = ftell(bin);
        fseek(bin, before + 20, SEEK_SET);
        int ch = fgetc(bin);
        fseek(bin, before + 20, SEEK_SET);
        fputc(ch ^ 0x40, bin);
        fseek(bin, after, SEEK_SET);
        /* replace the JSON entry just written by a marker */
        fprintf(json, ",\n  {\"type\":\"note\",\"text\":\"previous data packet (seq 17) is damaged on purpose\"}");
    }

    data_packet(21, SG4_FLAG_EXC_ON | SG4_FLAG_SHUNT_ON, gmix, 2, 7, 4);
    /* junk between packets, containing a false sync pattern */
    const uint8_t junk2[] = { 0xA5, 0x5A, 0x01, 0xFF, 0xFF, 0x33 };
    emit(junk2, sizeof junk2);
    data_packet(0xFFFFFFF0u, SG4_FLAG_EXC_FAULT | SG4_FLAG_ADC_FAULT, gmix, 7, 16, 5);
    text_packet("ev exc_fault short");

    fprintf(json, "\n],\"damaged_seq\":17}\n");
    fclose(bin); fclose(json);
    return 0;
}
