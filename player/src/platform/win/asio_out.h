/* ASIO-Ausgabe, 44,1 kHz. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

/* fills nframes x nch interleaved floats */
typedef void (*AsioRender)(float *out, int nch, int nframes);

/* prints the names of all installed drivers, opens none */
void asio_list(void);
/* the same names, one per line, into a buffer */
void asio_names(char *out, int len);
/* channels, sample rates and buffer of one driver as text; plays nothing */
void asio_info(const char *name, char *out, int len);
/* opens the first driver whose name contains name_part and nch of its outputs
 * (chs, from 0); returns 0 and the rate / block size it runs at */
int asio_open(const char *name_part, const int *chs, int nch, AsioRender render, float *rate, int *block,
              char *name_out, int name_len);
int asio_start(void);
typedef struct { volatile long blocks, late, over; volatile double load, load_max, gap_max; } AsioStat;
extern AsioStat g_asio;      /* Zähler seit dem Start; load = Anteil der Blockzeit */
void asio_close(void);

#ifdef __cplusplus
}
#endif
