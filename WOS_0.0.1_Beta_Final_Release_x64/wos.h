#ifndef WOS_H
#define WOS_H
#include <stdint.h>

typedef struct __attribute__((packed)) {
    uint32_t fb_addr;
    uint32_t fb_pitch;
    uint16_t fb_width;
    uint16_t fb_height;
    uint8_t  fb_bpp;
} BootInfo;

static inline void outb(uint16_t p, uint8_t v)  { __asm__ volatile ("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline uint8_t inb(uint16_t p)           { uint8_t r; __asm__ volatile ("inb %1,%0":"=a"(r):"Nd"(p)); return r; }
static inline void outw(uint16_t p, uint16_t v) { __asm__ volatile ("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline void outl(uint16_t p, uint32_t v) { __asm__ volatile ("outl %0,%1"::"a"(v),"Nd"(p)); }
static inline uint32_t inl(uint16_t p)          { uint32_t r; __asm__ volatile ("inl %1,%0":"=a"(r):"Nd"(p)); return r; }

#define CH_c 0x80
#define CH_C 0x81
#define CH_g 0x82
#define CH_G 0x83
#define CH_i 0x84
#define CH_I 0x85
#define CH_o 0x86
#define CH_O 0x87
#define CH_s 0x88
#define CH_S 0x89
#define CH_u 0x8A
#define CH_U 0x8B

/* String & Bellek & Zamanlayici */
void *memset(void *s, int c, uint64_t n);
void *memcpy(void *d, const void *s, uint64_t n);
int  str_eq(const char *a, const char *b);
int  str_starts(const char *s, const char *p);
int  str_len(const char *s);
void str_cpy(char *d, const char *s, int maxn);
void str_cat(char *d, const char *s);
void u32_to_str(uint32_t v, char *buf);
void hex_byte(uint8_t v, char *b);
void hex16(uint16_t v, char *b);
void pit_wait_ms(uint32_t ms);

/* Temiz Grafik Motoru (gfx.c) */
extern int fb_w, fb_h;
void gfx_init(BootInfo *bi);
void gfx_pixel(int x, int y, uint32_t c);
void gfx_rect(int x, int y, int w, int h, uint32_t c);
void gfx_rect_a(int x, int y, int w, int h, uint32_t c, int a);
void gfx_border(int x, int y, int w, int h, uint32_t c);
void gfx_rrect(int x, int y, int w, int h, int r, uint32_t c);
void gfx_rrect_a(int x, int y, int w, int h, int r, uint32_t c, int a);
void gfx_circle(int cx, int cy, int r, uint32_t c);
void gfx_ring(int cx, int cy, int ro, int ri, uint32_t c);
void gfx_text(int x, int y, const char *s, uint32_t fg);
void gfx_text2x(int x, int y, const char *s, uint32_t fg);
void gfx_wallpaper(int theme);
void gfx_boot_splash(void);
void gfx_present(void);

/* Asenkron Ag (net.c) */
typedef struct { uint8_t dev, cls; uint16_t vid, did; } PciDev;
extern PciDev pci_devs[24];
extern int pci_cnt, nic_found, nic_e1000, arp_ok, icmp_ok, dns_ok, http_ok;
extern const char *nic_name;
extern uint8_t nic_mac[6], gw_mac[6], resolved_ip[4];
extern uint32_t net_tx, net_rx, net_dl_pos;
extern int net_busy;
extern char http_raw_html[8192];
extern char http_status_line[64];
extern int  http_raw_len;

void pci_net_init(void);
int  net_step(void);
void net_send_arp(void);
void net_send_icmp_ping(uint8_t a, uint8_t b, uint8_t c, uint8_t d);
void net_start_http(const char *url);

#endif
