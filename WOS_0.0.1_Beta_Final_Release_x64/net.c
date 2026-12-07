#include "wos.h"

/* Asenkron Intel e1000 + ARP + ICMP + DNS + 8 KB HTTP Tarayici Yigini */
PciDev pci_devs[24];
int pci_cnt = 0, nic_found = 0, nic_e1000 = 0, arp_ok = 0, icmp_ok = 0, dns_ok = 0, http_ok = 0;
const char *nic_name = "Yok";
uint8_t nic_mac[6], gw_mac[6], resolved_ip[4];
uint32_t net_tx = 0, net_rx = 0, net_dl_pos = 0;
int net_busy = 0;
char http_raw_html[8192];
char http_status_line[64];
int  http_raw_len = 0;

typedef struct __attribute__((packed)) { uint64_t addr; uint16_t length, checksum; uint8_t status, errors; uint16_t special; } E1000Rx;
typedef struct __attribute__((packed)) { uint64_t addr; uint16_t length; uint8_t cso, cmd, status, css; uint16_t special; } E1000Tx;

static volatile uint32_t *e1000_mmio = 0;
static uint32_t rx_cur = 0, tx_cur = 0;
static E1000Rx rx_ring[8] __attribute__((aligned(16)));
static E1000Tx tx_ring[8] __attribute__((aligned(16)));
static uint8_t rx_bufs[8][2048] __attribute__((aligned(16)));
static uint8_t tx_bufs[8][2048] __attribute__((aligned(16)));

static uint8_t cmos_sec(void) { outb(0x70,0); uint8_t b=inb(0x71); return (uint8_t)((b&15)+(b>>4)*10); }
static uint32_t sec_diff(uint8_t s0) { uint8_t n=cmos_sec(); return (n>=s0)?(uint32_t)(n-s0):(uint32_t)(60+n-s0); }

static uint32_t pci_r(uint8_t b, uint8_t d, uint8_t f, uint8_t o) {
    outl(0xCF8, 0x80000000U|((uint32_t)b<<16)|((uint32_t)d<<11)|((uint32_t)f<<8)|(o&0xFC)); return inl(0xCFC);
}
static void pci_w(uint8_t b, uint8_t d, uint8_t f, uint8_t o, uint32_t v) {
    outl(0xCF8, 0x80000000U|((uint32_t)b<<16)|((uint32_t)d<<11)|((uint32_t)f<<8)|(o&0xFC)); outl(0xCFC, v);
}
static void e1000_w(uint32_t r, uint32_t v) { e1000_mmio[r/4] = v; }
static uint32_t e1000_r(uint32_t r) { return e1000_mmio[r/4]; }
static uint16_t e1000_ee(uint8_t a) {
    e1000_w(0x14, 1U|((uint32_t)a<<8));
    for (int i=0;i<40000;i++) { uint32_t v=e1000_r(0x14); if (v&16) return (uint16_t)(v>>16); }
    return 0;
}
static uint16_t ip_csum(const uint8_t *buf, int len) {
    uint32_t sum = 0;
    for (int i=0;i<len-1;i+=2) sum += ((uint32_t)buf[i]<<8)|buf[i+1];
    if (len&1) sum += (uint32_t)buf[len-1]<<8;
    while (sum>>16) sum = (sum&0xFFFF)+(sum>>16);
    return (uint16_t)(~sum);
}
static uint8_t *get_tx(void) { return tx_bufs[tx_cur]; }
static void tx_send(int len) {
    if (!nic_e1000) return;
    if (len < 60) len = 60;
    tx_ring[tx_cur].addr = (uint64_t)tx_bufs[tx_cur];
    tx_ring[tx_cur].length = (uint16_t)len;
    tx_ring[tx_cur].cmd = 0x0B; tx_ring[tx_cur].status = 0;
    tx_cur = (tx_cur + 1) % 8;
    e1000_w(0x3818, tx_cur); net_tx++;
}

void pci_net_init(void) {
    pci_cnt = 0; nic_found = 0; nic_e1000 = 0; 
    for (uint8_t d=0; d<32; d++) {
        uint32_t id = pci_r(0,d,0,0); uint16_t vid=id&0xFFFF, did=id>>16;
        if (vid==0xFFFF) continue;
        uint8_t cls = (uint8_t)(pci_r(0,d,0,8)>>24);
        if (pci_cnt < 24) { pci_devs[pci_cnt].dev=d; pci_devs[pci_cnt].vid=vid; pci_devs[pci_cnt].did=did; pci_devs[pci_cnt].cls=cls; pci_cnt++; }
        
        if (cls == 2 && !nic_found) {
            nic_found = 1;
            if (vid==0x8086 && (did==0x100E||did==0x100F||did==0x10D3)) {
                nic_name = "Intel PRO/1000 (e1000)";
                pci_w(0,d,0,4, pci_r(0,d,0,4)|6);
                uint32_t bar0 = pci_r(0,d,0,0x10) & 0xFFFFFFF0U;
                if (!bar0) continue;
                e1000_mmio = (volatile uint32_t *)(uint64_t)bar0;
                e1000_w(0x00D8, 0xFFFFFFFFU);
                e1000_w(0x0000, e1000_r(0x0000) | (1U << 6));
                uint32_t ral = e1000_r(0x5400), rah = e1000_r(0x5404);
                if (ral != 0 || (rah & 0xFFFF) != 0) {
                    nic_mac[0]=ral&255; nic_mac[1]=(ral>>8)&255; nic_mac[2]=(ral>>16)&255; nic_mac[3]=(ral>>24)&255;
                    nic_mac[4]=rah&255; nic_mac[5]=(rah>>8)&255;
                } else {
                    uint16_t m0=e1000_ee(0), m1=e1000_ee(1), m2=e1000_ee(2);
                    nic_mac[0]=m0&255; nic_mac[1]=m0>>8; nic_mac[2]=m1&255; nic_mac[3]=m1>>8; nic_mac[4]=m2&255; nic_mac[5]=m2>>8;
                }
                if ((nic_mac[0]|nic_mac[1]|nic_mac[2]|nic_mac[3]|nic_mac[4]|nic_mac[5]) == 0) {
                    nic_mac[0]=0x52; nic_mac[1]=0x54; nic_mac[2]=0x00; nic_mac[3]=0x12; nic_mac[4]=0x34; nic_mac[5]=0x56;
                }
                e1000_w(0x5400, (uint32_t)nic_mac[0]|((uint32_t)nic_mac[1]<<8)|((uint32_t)nic_mac[2]<<16)|((uint32_t)nic_mac[3]<<24));
                e1000_w(0x5404, (uint32_t)nic_mac[4]|((uint32_t)nic_mac[5]<<8)|0x80000000U);
                for (int i=0;i<8;i++) { rx_ring[i].addr=(uint64_t)&rx_bufs[i][0]; rx_ring[i].status=0; }
                e1000_w(0x2800,(uint32_t)(uint64_t)rx_ring); e1000_w(0x2804,0); e1000_w(0x2808,sizeof(rx_ring));
                e1000_w(0x2810,0); e1000_w(0x2818,7); e1000_w(0x0100,(1U<<1)|(1U<<3)|(1U<<4)|(1U<<15)|(1U<<26));
                memset(tx_ring,0,sizeof(tx_ring));
                e1000_w(0x3800,(uint32_t)(uint64_t)tx_ring); e1000_w(0x3804,0); e1000_w(0x3808,sizeof(tx_ring));
                e1000_w(0x3810,0); e1000_w(0x3818,0); e1000_w(0x0400,(1U<<1)|(1U<<3)|(15U<<4)|(64U<<12));
                nic_e1000 = 1;
                net_send_arp();
            } else if (vid==0x1022) nic_name="AMD PCnet";
            else if (vid==0x1AF4) nic_name="VirtIO-Net";
            else if (vid==0x10EC) nic_name="Realtek NIC";
            else nic_name="PCI Ag Karti";
        }
    }
}

void net_send_arp(void) {
    if (!nic_e1000) return;
    uint8_t *b = get_tx(); memset(b, 0, 60);
    for (int i=0;i<6;i++) { b[i]=0xFF; b[6+i]=nic_mac[i]; b[22+i]=nic_mac[i]; }
    b[12]=8; b[13]=6; b[15]=1; b[16]=8; b[18]=6; b[19]=4; b[21]=1;
    b[28]=10; b[30]=2; b[31]=15; b[38]=10; b[40]=2; b[41]=2;
    tx_send(60);
}

void net_send_icmp_ping(uint8_t a, uint8_t bb, uint8_t c, uint8_t d) {
    if (!nic_e1000) return;
    if (!arp_ok) { net_send_arp(); return; }
    uint8_t *b = get_tx(); memset(b, 0, 60);
    for (int i=0;i<6;i++) { b[i]=gw_mac[i]; b[6+i]=nic_mac[i]; }
    b[12]=8; b[13]=0;
    uint8_t *ip = b + 14; ip[0]=0x45; ip[3]=28; ip[8]=64; ip[9]=1;
    ip[12]=10; ip[13]=0; ip[14]=2; ip[15]=15; ip[16]=a; ip[17]=bb; ip[18]=c; ip[19]=d;
    uint16_t cs = ip_csum(ip, 20); ip[10]=cs>>8; ip[11]=cs&255;
    uint8_t *ic = ip + 20; ic[0]=8; ic[4]=0x12; ic[5]=0x34; ic[7]=1;
    uint16_t ics = ip_csum(ic, 8); ic[2]=ics>>8; ic[3]=ics&255;
    tx_send(60);
}

enum { J_IDLE=0, J_ARP=1, J_DNS=2, J_SYN=3, J_DATA=4 };
static int job = J_IDLE, j_hdr_done = 0, j_hdr_len = 0;
static uint8_t job_t0 = 0, tcp_dst[4];
static char j_host[64], j_path[64], j_hdr[512];
static uint16_t tcp_sport = 49600;
static uint32_t tcp_seq = 18000, tcp_ack = 0;

static void send_dns_pkt(const char *host) {
    uint8_t *b = get_tx(); memset(b, 0, 256);
    for (int i=0;i<6;i++) { b[i]=gw_mac[i]; b[6+i]=nic_mac[i]; }
    b[12]=8; b[13]=0;
    uint8_t *ip = b+14, *udp = ip+20, *dns = udp+8;
    dns[0]=0xAB; dns[1]=0xCD; dns[2]=0x01; dns[3]=0x00; dns[5]=1;
    int pos = 12; const char *p = host;
    while (*p) {
        int lp = pos++, cnt = 0;
        while (*p && *p != '.') { dns[pos++] = (uint8_t)*p++; cnt++; }
        dns[lp] = (uint8_t)cnt;
        if (*p == '.') p++;
    }
    dns[pos++]=0; dns[pos++]=0; dns[pos++]=1; dns[pos++]=0; dns[pos++]=1;
    int ulen = 8+pos, iplen = 20+ulen;
    ip[0]=0x45; ip[2]=iplen>>8; ip[3]=iplen&255; ip[8]=64; ip[9]=17;
    ip[12]=10; ip[13]=0; ip[14]=2; ip[15]=15; ip[16]=10; ip[17]=0; ip[18]=2; ip[19]=3;
    uint16_t cs = ip_csum(ip, 20); ip[10]=cs>>8; ip[11]=cs&255;
    udp[0]=0xCF; udp[1]=0x09; udp[2]=0; udp[3]=53; udp[4]=ulen>>8; udp[5]=ulen&255;
    tx_send(14 + iplen);
}

static void send_tcp80(uint8_t flags, const char *payload, int plen) {
    int iplen = 20 + 20 + plen;
    uint8_t *b = get_tx(); memset(b, 0, (uint64_t)(14 + iplen));
    for (int i=0;i<6;i++) { b[i]=gw_mac[i]; b[6+i]=nic_mac[i]; }
    b[12]=8; b[13]=0;
    uint8_t *ip = b + 14;
    ip[0]=0x45; ip[2]=iplen>>8; ip[3]=iplen&255; ip[8]=64; ip[9]=6;
    ip[12]=10; ip[13]=0; ip[14]=2; ip[15]=15;
    ip[16]=tcp_dst[0]; ip[17]=tcp_dst[1]; ip[18]=tcp_dst[2]; ip[19]=tcp_dst[3];
    uint16_t cs = ip_csum(ip, 20); ip[10]=cs>>8; ip[11]=cs&255;
    uint8_t *tc = ip + 20;
    tc[0]=tcp_sport>>8; tc[1]=tcp_sport&255; tc[2]=0; tc[3]=80;
    tc[4]=tcp_seq>>24; tc[5]=tcp_seq>>16; tc[6]=tcp_seq>>8; tc[7]=tcp_seq&255;
    tc[8]=tcp_ack>>24; tc[9]=tcp_ack>>16; tc[10]=tcp_ack>>8; tc[11]=tcp_ack&255;
    tc[12]=0x50; tc[13]=flags; tc[14]=0xFF; tc[15]=0xFF;
    if (plen > 0) memcpy(tc + 20, payload, (uint64_t)plen);
    uint8_t ps[12] = {10,0,2,15, tcp_dst[0],tcp_dst[1],tcp_dst[2],tcp_dst[3], 0,6, (uint8_t)((20+plen)>>8), (uint8_t)((20+plen)&255)};
    uint32_t sum = 0;
    for (int i=0;i<12;i+=2) sum += ((uint32_t)ps[i]<<8)|ps[i+1];
    for (int i=0;i<20+plen-1;i+=2) sum += ((uint32_t)tc[i]<<8)|tc[i+1];
    if ((20+plen)&1) sum += (uint32_t)tc[20+plen-1]<<8;
    while (sum>>16) sum = (sum&0xFFFF)+(sum>>16);
    uint16_t tcs = (uint16_t)(~sum); tc[16]=tcs>>8; tc[17]=tcs&255;
    tx_send(14 + iplen);
}

static void parse_dns(const uint8_t *dns, int dlen) {
    if (dlen < 12) return;
    int qd=((int)dns[4]<<8)|dns[5], an=((int)dns[6]<<8)|dns[7], pos=12;
    for (int q=0;q<qd && pos<dlen;q++) {
        while (pos<dlen && dns[pos]!=0) { if ((dns[pos]&0xC0)==0xC0) { pos+=2; goto qd_end; } pos+=dns[pos]+1; }
        pos++; qd_end: pos+=4;
    }
    for (int a=0;a<an && pos+10<dlen;a++) {
        if ((dns[pos]&0xC0)==0xC0) pos+=2; else { while(pos<dlen && dns[pos]!=0) pos+=dns[pos]+1; pos++; }
        if (pos+10>dlen) break;
        uint16_t rt=((uint16_t)dns[pos]<<8)|dns[pos+1], rl=((uint16_t)dns[pos+8]<<8)|dns[pos+9];
        pos += 10;
        if (rt==1 && rl==4 && pos+4<=dlen) { for(int i=0;i<4;i++) resolved_ip[i]=dns[pos+i]; dns_ok=1; return; }
        pos += rl;
    }
}

void net_start_http(const char *url) {
    if (!nic_e1000) { str_cpy(http_status_line, "Intel e1000 ag karti yok!", 64); return; }
    const char *p = url; if (str_starts(p, "http://")) p += 7;
    int hi = 0; while (*p && *p != '/' && hi < 60) j_host[hi++] = *p++;
    j_host[hi] = 0;
    if (*p == '/') str_cpy(j_path, p, 64); else str_cpy(j_path, "/", 64);

    http_raw_html[0] = 0; http_raw_len = 0; net_dl_pos = 0;
    j_hdr_done = 0; j_hdr_len = 0; http_status_line[0] = 0;
    dns_ok = 0; http_ok = 0; net_busy = 1; job_t0 = cmos_sec();
    if (!arp_ok) { job = J_ARP; net_send_arp(); }
    else         { job = J_DNS; send_dns_pkt(j_host); }
}

int net_step(void) {
    if (!nic_e1000) return 0;
    int changed = 0;
    while (rx_ring[rx_cur].status & 1) {
        uint8_t *p = rx_bufs[rx_cur];
        uint16_t len = rx_ring[rx_cur].length;
        net_rx++; changed = 1;
        if (p[12]==8 && p[13]==6 && p[20]==0 && p[21]==2) {
            arp_ok = 1; for (int i=0;i<6;i++) gw_mac[i]=p[22+i];
            if (job == J_ARP) { job = J_DNS; job_t0 = cmos_sec(); send_dns_pkt(j_host); }
        } else if (p[12]==8 && p[13]==0) {
            uint8_t *ip = p + 14;
            if (ip[9]==1 && ip[20]==0) { icmp_ok = 1; }
            else if (ip[9]==17) {
                uint8_t *udp = ip + 20;
                uint16_t sp = ((uint16_t)udp[0]<<8)|udp[1];
                if (sp == 53 && len > 54) {
                    int ulen = ((int)udp[4]<<8)|udp[5];
                    if (ulen > 12) parse_dns(udp + 8, ulen - 8);
                    if (dns_ok && job == J_DNS) {
                        for (int i=0;i<4;i++) tcp_dst[i]=resolved_ip[i];
                        tcp_sport++; tcp_seq += 2000; tcp_ack = 0;
                        job = J_SYN; job_t0 = cmos_sec();
                        send_tcp80(0x02, 0, 0);
                    }
                }
            } else if (ip[9]==6) {
                uint8_t *tc = ip + 20;
                uint16_t dport = ((uint16_t)tc[2]<<8)|tc[3];
                if (dport == tcp_sport) {
                    uint8_t fl = tc[13];
                    uint32_t rseq = ((uint32_t)tc[4]<<24)|((uint32_t)tc[5]<<16)|((uint32_t)tc[6]<<8)|tc[7];
                    if (job == J_SYN && (fl & 0x12) == 0x12) {
                        tcp_seq++; tcp_ack = rseq + 1; job = J_DATA; job_t0 = cmos_sec();
                        char req[160] = "GET "; str_cat(req, j_path);
                        str_cat(req, " HTTP/1.0\r\nHost: "); str_cat(req, j_host);
                        str_cat(req, "\r\nUser-Agent: WOS/0.0.1\r\nConnection: close\r\n\r\n");
                        send_tcp80(0x18, req, str_len(req));
                        tcp_seq += (uint32_t)str_len(req);
                    } else if (job == J_DATA) {
                        int hdr = 14 + ((ip[0]&15)*4) + ((tc[12]>>4)*4);
                        int iplen = ((int)ip[2]<<8)|ip[3];
                        int dlen = (14 + iplen) - hdr;
                        if (dlen > 0 && hdr < len) {
                            job_t0 = cmos_sec();
                            const uint8_t *data = p + hdr;
                            if (!j_hdr_done) {
                                int cp = (j_hdr_len + dlen < 510) ? dlen : (510 - j_hdr_len);
                                if (cp > 0) { memcpy(j_hdr + j_hdr_len, data, (uint64_t)cp); j_hdr_len += cp; j_hdr[j_hdr_len]=0; }
                                if (http_status_line[0] == 0) {
                                    int k=0; while (k<j_hdr_len && k<60 && j_hdr[k]!='\r' && j_hdr[k]!='\n') { http_status_line[k]=j_hdr[k]; k++; }
                                    http_status_line[k]=0;
                                }
                                for (int i=0; i<j_hdr_len-3; i++) {
                                    if (j_hdr[i]=='\r'&&j_hdr[i+1]=='\n'&&j_hdr[i+2]=='\r'&&j_hdr[i+3]=='\n') {
                                        int rem = j_hdr_len - (i+4);
                                        if (rem>0 && http_raw_len + rem < 8188) {
                                            memcpy(http_raw_html + http_raw_len, j_hdr + i + 4, (uint64_t)rem);
                                            http_raw_len += rem; http_raw_html[http_raw_len]=0; net_dl_pos=(uint32_t)http_raw_len;
                                        }
                                        j_hdr_done = 1; break;
                                    }
                                }
                            } else if (http_raw_len < 8188) {
                                int cp = (http_raw_len + dlen < 8188) ? dlen : (8188 - http_raw_len);
                                memcpy(http_raw_html + http_raw_len, data, (uint64_t)cp);
                                http_raw_len += cp; http_raw_html[http_raw_len]=0; net_dl_pos=(uint32_t)http_raw_len;
                            }
                            tcp_ack = rseq + (uint32_t)dlen;
                            send_tcp80(0x10, 0, 0);
                        }
                        if ((fl & 0x05) || http_raw_len >= 8188) {
                            tcp_ack++; send_tcp80(0x11, 0, 0);
                            http_ok = 1; job = J_IDLE; net_busy = 0;
                        }
                    }
                }
            }
        }
        rx_ring[rx_cur].status = 0;
        uint32_t o = rx_cur; rx_cur = (rx_cur + 1) % 8;
        e1000_w(0x2818, o);
    }
    if (job != J_IDLE) {
        uint32_t el = sec_diff(job_t0);
        if ((job==J_ARP && el>=3) || (job==J_DNS && el>=4) || (job==J_SYN && el>=5) || (job==J_DATA && el>=4)) {
            if (http_status_line[0] == 0) {
                if (job==J_ARP) str_cpy(http_status_line, "Hata: Ag gecidi (ARP) yanit yok", 64);
                else if (job==J_DNS) str_cpy(http_status_line, "Hata: DNS zaman asimi", 64);
                else str_cpy(http_status_line, "Hata: Sunucu yanit vermedi (Port 80)", 64);
            }
            http_ok = (http_raw_len > 0); job = J_IDLE; net_busy = 0; changed = 1;
        }
    }
    return changed;
}
