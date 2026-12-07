#include "wos.h"

static void sys_shutdown(void) { outw(0x4004,0x3400); outw(0x0604,0x2000); outw(0xB004,0x2000); for(;;) __asm__ volatile("cli;hlt"); }
static void sys_reboot(void)   { outb(0x64,0xFE); for(;;) __asm__ volatile("cli;hlt"); }

static char cpu_brand[52]; static uint32_t boot_sec = 0;
static void read_cpuid(void) {
    uint32_t a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a):"a"(0x80000000):"ebx","ecx","edx");
    if (a < 0x80000004) { cpu_brand[0]='?'; cpu_brand[1]=0; return; }
    uint32_t *p = (uint32_t *)cpu_brand;
    for (uint32_t i=0;i<3;i++) {
        __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x80000002+i));
        p[i*4]=a; p[i*4+1]=b; p[i*4+2]=c; p[i*4+3]=d;
    }
    cpu_brand[48]=0;
}
static uint8_t cmos_r(uint8_t r) { outb(0x70,r); return inb(0x71); }
static uint8_t bcd2bin(uint8_t b) { return (uint8_t)((b&15)+(b>>4)*10); }
static uint32_t rtc_secs(void) { return (uint32_t)bcd2bin(cmos_r(4))*3600U + (uint32_t)bcd2bin(cmos_r(2))*60U + bcd2bin(cmos_r(0)); }
static void get_time(char *o) {
    uint8_t s=bcd2bin(cmos_r(0)), m=bcd2bin(cmos_r(2)), h=bcd2bin(cmos_r(4));
    o[0]='0'+h/10; o[1]='0'+h%10; o[2]=':'; o[3]='0'+m/10; o[4]='0'+m%10; o[5]=':'; o[6]='0'+s/10; o[7]='0'+s%10; o[8]=0;
}
static void get_date(char *o) {
    uint8_t d=bcd2bin(cmos_r(7)), m=bcd2bin(cmos_r(8)), y=bcd2bin(cmos_r(9));
    o[0]='0'+d/10; o[1]='0'+d%10; o[2]='.'; o[3]='0'+m/10; o[4]='0'+m%10; o[5]='.'; o[6]='2'; o[7]='0'; o[8]='0'+y/10; o[9]='0'+y%10; o[10]=0;
}

/* --- RAMFS (Ad Degistirme + Olusturma + Silme) --- */
#define MAX_FILES 16
#define MAX_FSIZE 512
typedef struct { int used; char name[24]; char data[MAX_FSIZE]; int len; } RamFile;
static RamFile ramfs[MAX_FILES];
static int edit_idx = 0, rename_idx = -1, rename_len = 0;
static char rename_buf[24];

static int fs_find(const char *n) { for(int i=0;i<MAX_FILES;i++) if(ramfs[i].used && str_eq(ramfs[i].name,n)) return i; return -1; }
static int fs_put(const char *n, const char *c) {
    int i = fs_find(n); if (i<0) for (int k=0;k<MAX_FILES;k++) if (!ramfs[k].used) { i=k; break; }
    if (i<0) return -1;
    ramfs[i].used=1; str_cpy(ramfs[i].name,n,24); str_cpy(ramfs[i].data,c,MAX_FSIZE);
    ramfs[i].len=str_len(ramfs[i].data); return i;
}
static void fs_init(void) {
    fs_put("hosgeldin.txt", "WOS 0.0.1 Beta Final (64-bit)\n- Dosyalar uygulamasindan dosya adini degistirebilirsin!\n- WOS Web'de mavi linklere tiklayip gezinebilirsin.\n- Pencereleri [-], [+], [x] ile animasyonlu yonet.");
    fs_put("wos.html", "<h1>WOS 0.0.1 Beta Yerel Sayfa</h1><p>Bu sayfa RAMFS icindeki wos.html dosyasindan gelir.</p><p>Link testi:</p><a href=\"http://info.cern.ch\">CERN Ilk Web Sitesine Git (Tikla)</a><br><a href=\"wos://home\">WOS Ana Sayfaya Don</a>");
    fs_put("notlar.txt", "Komutlar: time, date, uptime, mv, ls, cat, neofetch, calc, shutdown");
    edit_idx = 0;
}

/* --- PS/2 Klavye & Klasik Fare Imleci --- */
static int kb_tr = 1, kb_shift = 0;
static int mx = 512, my = 384, mbtn = 0, mprev = 0;
static uint8_t mpkt[3]; static int midx = 0;
static void ps2_ww(void) { for(int i=0;i<100000;i++) if(!(inb(0x64)&2)) return; }
static void ps2_wr(void) { for(int i=0;i<100000;i++) if(inb(0x64)&1) return; }
static void ps2_mw(uint8_t v) { ps2_ww(); outb(0x64,0xD4); ps2_ww(); outb(0x60,v); ps2_wr(); (void)inb(0x60); }
static void ps2_init_mouse(void) {
    ps2_ww(); outb(0x64,0xA8); ps2_ww(); outb(0x64,0x20); ps2_wr();
    uint8_t s = inb(0x60) & (uint8_t)~0x23;
    ps2_ww(); outb(0x64,0x60); ps2_ww(); outb(0x60,s);
    ps2_mw(0xF6); ps2_mw(0xF4);
}
static const uint8_t sc_en[128] = {
    0,27,'1','2','3','4','5','6','7','8','9','0','-','=',8,9,'q','w','e','r','t','y','u','i','o','p','[',']',13,0,'a','s',
    'd','f','g','h','j','k','l',';','\'','`',0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' '
};
static const uint8_t sc_en_s[128] = {
    0,27,'!','@','#','$','%','^','&','*','(',')','_','+',8,9,'Q','W','E','R','T','Y','U','I','O','P','{','}',13,0,'A','S',
    'D','F','G','H','J','K','L',':','"','~',0,'|','Z','X','C','V','B','N','M','<','>','?',0,'*',0,' '
};
static const uint8_t sc_tr[128] = {
    0,27,'1','2','3','4','5','6','7','8','9','0','*','-',8,9,'q','w','e','r','t','y','u',CH_i,'o','p',CH_g,CH_u,13,0,'a','s',
    'd','f','g','h','j','k','l',CH_s,'i','"',0,',','z','x','c','v','b','n','m',CH_o,CH_c,'.',0,'*',0,' '
};
static const uint8_t sc_tr_s[128] = {
    0,27,'!','\'','^','+','%','&','/','(',')','=','?','_',8,9,'Q','W','E','R','T','Y','U','I','O','P',CH_G,CH_U,13,0,'A','S',
    'D','F','G','H','J','K','L',CH_S,CH_I,'~',0,';','Z','X','C','V','B','N','M',CH_O,CH_C,':',0,'*',0,' '
};
static uint8_t ps2_poll(int *moved) {
    uint8_t st = inb(0x64); if (!(st&1)) return 0;
    uint8_t d = inb(0x60);
    if (st & 0x20) {
        if (midx==0 && !(d&8)) return 0;
        mpkt[midx++] = d;
        if (midx == 3) {
            midx = 0; mbtn = mpkt[0] & 7;
            mx += (int)(int8_t)mpkt[1]; my -= (int)(int8_t)mpkt[2];
            if (mx < 0) mx = 0;
            if (mx > fb_w - 2) mx = fb_w - 2;
            if (my < 0) my = 0;
            if (my > fb_h - 2) my = fb_h - 2;
            if (moved) *moved = 1;
        }
        return 0;
    }
    if (d==0x2A||d==0x36) { kb_shift=1; return 0; }
    if (d==0xAA||d==0xB6) { kb_shift=0; return 0; }
    if ((d&0x80) || d>=128) return 0;
    const uint8_t *t = kb_tr ? (kb_shift ? sc_tr_s : sc_tr) : (kb_shift ? sc_en_s : sc_en);
    return t[d];
}

/* Klasik keskin ok fare imleci */
static const uint16_t arrow_bmp[14] = {
    0x8000,0xC000,0xE000,0xF000,0xF800,0xFC00,0xFE00,0xFF00,0xFF80,0xF800,0xDC00,0x8E00,0x0E00,0x0600
};
static void draw_mouse(void) {
    for (int r=0;r<14;r++) for (int c=0;c<10;c++) if (arrow_bmp[r]&(0x8000>>c)) {
        gfx_pixel(mx+c+1, my+r+1, 0x000000);
        gfx_pixel(mx+c, my+r, 0xFFFFFF);
    }
}

/* --- 6 Uygulamali WOS Pencere Yoneticisi + Animasyonlar --- */
enum { W_TERM=0, W_WEB=1, W_FILES=2, W_NOTES=3, W_CALC=4, W_SET=5, NUM_WINS=6 };
typedef struct { int open, minz, maxd, x, y, w, h, ox, oy, ow, oh; const char *title; } Win;
static Win wins[NUM_WINS];
static int z_order[NUM_WINS], top_win = -1;

#define GRID_W 92
#define GRID_H 92
#define GRID_OX 22
#define GRID_OY 46
typedef struct { int gx, gy, x, y, app_id, sel; const char *label; } Icon;
static Icon icons[NUM_WINS];

static int activities_open = 0, power_open = 0, wp_theme = 0;
static int drag_mode = 0, drag_id = -1, drag_ox = 0, drag_oy = 0, drag_sx = 0, drag_sy = 0;
static int sel_x1 = 0, sel_y1 = 0, sel_x2 = 0, sel_y2 = 0;

/* Tiklanabilir Tarayici Linkleri + Gecmis Yigini */
#define MAX_LINKS 32
typedef struct { int x, y, w, h; char href[96]; } WebLink;
static WebLink web_links[MAX_LINKS];
static int web_link_cnt = 0;
static char web_hist[8][96]; static int web_hpos = 0;
static char web_url[96] = "wos://home"; static int web_len = 10, web_focus = 0, web_scroll = 0;

/* Terminal & Hesap */
#define T_ROWS 24
#define T_COLS 72
static char t_lines[T_ROWS][T_COLS+1]; static uint32_t t_cols[T_ROWS]; static int t_cnt = 0;
static char cmd_buf[64]; static int cmd_len = 0;
static char calc_disp[32] = "0"; static int32_t calc_acc = 0, calc_cur = 0; static char calc_op = 0;

static void render_all(void);

/* Pencere Acma / Gizleme / Tam Ekran Animasyonu */
static void anim_box(int x0, int y0, int w0, int h0, int x1, int y1, int w1, int h1) {
    /* Ease-out 10 adimlik yumusak pencere karti animasyonu */
    const int ease[10] = {24, 45, 63, 78, 89, 96, 100, 100, 100, 100};
    for (int s = 0; s < 7; s++) {
        render_all();
        int p = ease[s];
        int x = x0 + ((x1 - x0) * p) / 100;
        int y = y0 + ((y1 - y0) * p) / 100;
        int w = w0 + ((w1 - w0) * p) / 100;
        int h = h0 + ((h1 - h0) * p) / 100;
        gfx_rrect_a(x + 6, y + 8, w, h, 12, 0x000000, 75);
        gfx_rrect_a(x, y, w, h, 12, 0x1E1E26, 195);
        if (h > 36) gfx_rrect_a(x, y, w, 34, 12, 0x32323E, 210);
        gfx_border(x, y, w, h, 0x62A0EA);
        draw_mouse();
        gfx_present();
        pit_wait_ms(12);
    }
}

static void snap_icon(int idx) {
    int col = (icons[idx].x - GRID_OX + GRID_W/2) / GRID_W;
    int row = (icons[idx].y - GRID_OY + GRID_H/2) / GRID_H;
    int mc = (fb_w - 40)/GRID_W - 1, mr = (fb_h - 140)/GRID_H - 1;
    if (col < 0) col = 0;
    if (col > mc) col = mc;
    if (row < 0) row = 0;
    if (row > mr) row = mr;
    int busy = 0;
    for (int i=0;i<NUM_WINS;i++) if (i!=idx && icons[i].gx==col && icons[i].gy==row) busy = 1;
    if (busy) { col = icons[idx].gx; row = icons[idx].gy; }
    icons[idx].gx = col; icons[idx].gy = row;
    icons[idx].x = GRID_OX + col * GRID_W; icons[idx].y = GRID_OY + row * GRID_H;
}
static void icons_reset(void) {
    const char *lb[NUM_WINS] = {"Terminal","WOS Web","Dosyalar","Notlar","Hesap","Ayarlar"};
    for (int i=0;i<NUM_WINS;i++) {
        icons[i].gx = (i < 5) ? 0 : 1; icons[i].gy = (i < 5) ? i : (i - 5);
        icons[i].x = GRID_OX + icons[i].gx * GRID_W; icons[i].y = GRID_OY + icons[i].gy * GRID_H;
        icons[i].app_id = i; icons[i].sel = 0; icons[i].label = lb[i];
    }
}

static void bring_front(int w) {
    int p = -1; for (int i=0;i<NUM_WINS;i++) if (z_order[i]==w) { p=i; break; }
    if (p >= 0) { for (int i=p;i<NUM_WINS-1;i++) z_order[i]=z_order[i+1]; z_order[NUM_WINS-1]=w; }
    top_win = w;
}
static void open_win(int w) {
    int was_hidden = (!wins[w].open || wins[w].minz);
    activities_open = 0; power_open = 0;
    if (was_hidden) {
        int dw = 364, dx = (fb_w - dw)/2 + 14 + w * 57, dy = fb_h - 60;
        anim_box(dx, dy, 48, 48, wins[w].x, wins[w].y, wins[w].w, wins[w].h);
    }
    wins[w].open = 1; wins[w].minz = 0;
    bring_front(w);
}
static void min_win(int w) {
    int dw = 364, dx = (fb_w - dw)/2 + 14 + w * 57, dy = fb_h - 60;
    wins[w].minz = 1; top_win = -1;
    for (int i=NUM_WINS-1;i>=0;i--) if (wins[z_order[i]].open && !wins[z_order[i]].minz) { top_win=z_order[i]; break; }
    anim_box(wins[w].x, wins[w].y, wins[w].w, wins[w].h, dx, dy, 48, 48);
}
static void close_win(int w) {
    int cx = wins[w].x + wins[w].w/2, cy = wins[w].y + wins[w].h/2;
    wins[w].open = 0; wins[w].minz = 0; top_win = -1;
    for (int i=NUM_WINS-1;i>=0;i--) if (wins[z_order[i]].open && !wins[z_order[i]].minz) { top_win=z_order[i]; break; }
    anim_box(wins[w].x, wins[w].y, wins[w].w, wins[w].h, cx-20, cy-15, 40, 30);
}
static void toggle_max(int id) {
    Win *w = &wins[id];
    if (!w->maxd) {
        w->ox=w->x; w->oy=w->y; w->ow=w->w; w->oh=w->h;
        anim_box(w->x, w->y, w->w, w->h, 0, 30, fb_w, fb_h-100);
        w->x=0; w->y=30; w->w=fb_w; w->h=fb_h-100; w->maxd=1;
    } else {
        anim_box(w->x, w->y, w->w, w->h, w->ox, w->oy, w->ow, w->oh);
        w->x=w->ox; w->y=w->oy; w->w=w->ow; w->h=w->oh; w->maxd=0;
    }
}

/* URL Cozumleme (Goreli + Mutlak Linkler) */
static void web_go(const char *href, int push_hist) {
    char target[96];
    if (str_starts(href, "http://") || str_starts(href, "wos://")) {
        str_cpy(target, href, 96);
    } else if (str_starts(href, "https://")) {
        /* Duz HTTP deneyelim */
        str_cpy(target, "http://", 96);
        str_cat(target, href + 8);
    } else if (str_starts(web_url, "http://")) {
        /* Goreli linki mevcut alan adina ekle */
        str_cpy(target, "http://", 96);
        const char *p = web_url + 7; int k = 7;
        while (*p && *p != '/' && k < 80) target[k++] = *p++;
        target[k] = 0;
        if (href[0] != '/') str_cat(target, "/");
        str_cat(target, href);
    } else {
        str_cpy(target, href, 96);
    }
    if (push_hist && !str_eq(web_url, target)) {
        if (web_hpos < 7) web_hpos++;
        str_cpy(web_hist[web_hpos], web_url, 96);
    }
    str_cpy(web_url, target, 96);
    web_len = str_len(web_url);
    web_scroll = 0;
    if (str_starts(web_url, "http://")) net_start_http(web_url);
}

static void term_print(const char *s, uint32_t c) {
    if (t_cnt >= T_ROWS) {
        for (int i=1;i<T_ROWS;i++) { memcpy(t_lines[i-1],t_lines[i],T_COLS+1); t_cols[i-1]=t_cols[i]; }
        t_cnt = T_ROWS - 1;
    }
    int n = str_len(s); if (n > T_COLS) n = T_COLS;
    memcpy(t_lines[t_cnt], s, (uint64_t)n); t_lines[t_cnt][n]=0; t_cols[t_cnt]=c; t_cnt++;
}
static const char *pci_cname(uint8_t c) {
    if (c==1) return "Depolama"; if (c==2) return "Ag Karti"; if (c==3) return "VGA";
    if (c==6) return "Kopru"; if (c==12) return "USB"; return "Donanim";
}
static int parse_int(const char **p, int32_t *out) {
    while (**p==' ') (*p)++;
    int neg=0; if (**p=='-') { neg=1; (*p)++; }
    if (**p<'0'||**p>'9') return 0;
    int32_t v=0; while (**p>='0'&&**p<='9') { v=v*10+(**p-'0'); (*p)++; }
    *out = neg ? -v : v; return 1;
}

static void exec_cmd(const char *c) {
    if (!c[0]) return;
    if (str_eq(c,"help")) {
        term_print("=== WOS 0.0.1 Beta Final Komutlar ===", 0xFACC15);
        term_print("Zaman : time, date, uptime", 0x38BDF8);
        term_print("Dosya : ls, cat <f>, touch <f>, write <f> <t>, mv <a b>, rm <f>, edit <f>", 0xE2E8F0);
        term_print("Sistem: neofetch, info, uname, whoami, hostname, free, ps, lspci, df, pwd", 0xE2E8F0);
        term_print("Arac  : calc <a> <op> <b>, echo <t>, ping, curl <http://...>", 0xE2E8F0);
        term_print("Ayar  : lang tr|en, theme 0|1|2, cls, clear, reboot, shutdown", 0x4ADE80);
    } else if (str_eq(c,"cls")||str_eq(c,"clear")) t_cnt=0;
    else if (str_eq(c,"time"))   { char o[48]="Saat: ", t[16]; get_time(t); str_cat(o,t); term_print(o,0xFACC15); }
    else if (str_eq(c,"date"))   { char o[48]="Tarih: ", d[16], t[16]; get_date(d); get_time(t); str_cat(o,d); str_cat(o,"  Saat: "); str_cat(o,t); term_print(o,0xFACC15); }
    else if (str_eq(c,"uptime")) { uint32_t d=rtc_secs()>=boot_sec?rtc_secs()-boot_sec:0; char u[48]="Calisma suresi: ", n[12]; u32_to_str(d,n); str_cat(u,n); str_cat(u," sn"); term_print(u,0x4ADE80); }
    else if (str_eq(c,"pwd"))      term_print("/home/wos (RAMFS)", 0x38BDF8);
    else if (str_eq(c,"whoami"))   term_print("wos (root)", 0x4ADE80);
    else if (str_eq(c,"hostname")) term_print("wos-x64", 0x38BDF8);
    else if (str_eq(c,"uname"))    term_print("WOS 0.0.1 Beta Final x86_64", 0xC084FC);
    else if (str_eq(c,"free"))     term_print("Backbuffer: 3 MB | RAMFS: 8 KB | 64-bit Map: 4 GB", 0x4ADE80);
    else if (str_eq(c,"ps"))       term_print("1:kernel  2:wos-wm  3:e1000-http", 0x38BDF8);
    else if (str_eq(c,"df")) {
        int u=0, by=0; for(int i=0;i<MAX_FILES;i++) if(ramfs[i].used){u++;by+=ramfs[i].len;}
        char b[64]="RAMFS: ", n1[8], n2[12]; u32_to_str((uint32_t)u,n1); u32_to_str((uint32_t)by,n2);
        str_cat(b,n1); str_cat(b,"/16 dosya, "); str_cat(b,n2); str_cat(b," bayt"); term_print(b,0x38BDF8);
    } else if (str_eq(c,"ls")) {
        for (int i=0;i<MAX_FILES;i++) if (ramfs[i].used) {
            char b[56]="  ", nb[10]; u32_to_str((uint32_t)ramfs[i].len,nb);
            str_cat(b,ramfs[i].name); str_cat(b," ("); str_cat(b,nb); str_cat(b,"B)"); term_print(b,0x4ADE80);
        }
    } else if (str_starts(c,"cat ")) { int i=fs_find(c+4); if(i<0) term_print("Yok!",0xF87171); else term_print(ramfs[i].data,0xE2E8F0); }
    else if (str_starts(c,"touch ")) { fs_put(c+6,""); term_print("Olusturuldu.",0x4ADE80); }
    else if (str_starts(c,"write ")) {
        const char *p=c+6; char fn[24]; int k=0;
        while (*p && *p!=' ' && k<23) fn[k++]=*p++;
        fn[k]=0; if (*p==' ') p++;
        if (fn[0]) { fs_put(fn,p); term_print("Yazildi.",0x4ADE80); }
    } else if (str_starts(c,"mv ")) {
        const char *p=c+3; char f1[24], f2[24]; int k=0;
        while (*p && *p!=' ' && k<23) f1[k++]=*p++;
        f1[k]=0; if (*p==' ') p++;
        str_cpy(f2, p, 24);
        int i = fs_find(f1);
        if (i>=0 && f2[0]) { str_cpy(ramfs[i].name, f2, 24); term_print("Dosya adi degistirildi.", 0x4ADE80); }
        else term_print("Kullanim: mv eski.txt yeni.txt", 0xF87171);
    } else if (str_starts(c,"rm "))   { int i=fs_find(c+3); if(i>=0){ramfs[i].used=0; term_print("Silindi.",0xFACC15);} }
    else if (str_starts(c,"edit "))   { int i=fs_find(c+5); if(i<0) i=fs_put(c+5,""); if(i>=0){edit_idx=i; open_win(W_NOTES);} }
    else if (str_eq(c,"neofetch")||str_eq(c,"info")) {
        term_print("WOS 0.0.1 Beta WOS v2 (64-bit x86_64 C)", 0xC084FC);
        char b[68]="CPU : "; str_cat(b,cpu_brand); term_print(b,0x4ADE80);
        char n[68]="NIC : "; str_cat(n,nic_name); term_print(n,0x38BDF8);
    } else if (str_eq(c,"lspci")) {
        for (int i=0;i<pci_cnt && i<12;i++) {
            char b[56]="[", v[6], d[6]; hex16(pci_devs[i].vid,v); hex16(pci_devs[i].did,d);
            str_cat(b,v); str_cat(b,":"); str_cat(b,d); str_cat(b,"] "); str_cat(b,pci_cname(pci_devs[i].cls));
            term_print(b, pci_devs[i].cls==2?0x4ADE80:0xCBD5E1);
        }
    } else if (str_starts(c,"calc ")) {
        const char *p=c+5; int32_t a=0, b=0;
        if (!parse_int(&p,&a)) { term_print("Kullanim: calc 15 * 4",0xF87171); return; }
        while (*p==' ') p++;
        char op=*p++;
        if (!parse_int(&p,&b) || (op=='/' && b==0)) { term_print("Hatali islem!",0xF87171); return; }
        int32_t r=(op=='+')?(a+b):(op=='-')?(a-b):(op=='*')?(a*b):(op=='/')?(a/b):0;
        char o[40]="Sonuc: ", n[16]; if(r<0){str_cat(o,"-");u32_to_str((uint32_t)(-r),n);} else u32_to_str((uint32_t)r,n);
        str_cat(o,n); term_print(o,0x4ADE80);
    } else if (str_eq(c,"ping")) {
        net_send_arp(); net_send_icmp_ping(10,0,2,2);
        for (volatile int t=0;t<250000;t++) net_step();
        term_print(arp_ok ? "ARP 10.0.2.2: OK" : "ARP bekleniyor", arp_ok?0x4ADE80:0xFACC15);
        term_print(icmp_ok ? "ICMP Ping 10.0.2.2: OK!" : "ICMP gonderildi", icmp_ok?0x4ADE80:0x38BDF8);
    } else if (str_starts(c,"curl ")) { web_go(c+5, 1); open_win(W_WEB); }
    else if (str_eq(c,"lang tr"))  { kb_tr=1; term_print("TR-Q aktif.", 0x4ADE80); }
    else if (str_eq(c,"lang en"))  { kb_tr=0; term_print("EN-US active.", 0x4ADE80); }
    else if (str_eq(c,"theme 0"))  wp_theme=0;
    else if (str_eq(c,"theme 1"))  wp_theme=1;
    else if (str_eq(c,"theme 2"))  wp_theme=2;
    else if (str_starts(c,"echo ")) term_print(c+5, 0xFFFFFF);
    else if (str_eq(c,"reboot"))   sys_reboot();
    else if (str_eq(c,"shutdown")) sys_shutdown();
    else term_print("Bilinmeyen komut! 'help' yazin.", 0xF87171);
}

/* --- Temiz Flat Uygulama Ikonlari (6 Uygulama) --- */
static void draw_glyph(int x, int y, int id) {
    uint32_t cols[NUM_WINS] = {0x242736, 0x2563EB, 0xEAB308, 0x0EA5E9, 0x10B981, 0x64748B};
    gfx_rrect(x, y, 48, 48, 12, cols[id]);
    if (id == W_TERM)       gfx_text2x(x+8, y+16, ">_", 0x4ADE80);
    else if (id == W_WEB)   { gfx_ring(x+24,y+24,14,12,0xFFFFFF); gfx_rect(x+11,y+23,26,2,0xFFFFFF); gfx_rect(x+23,y+11,2,26,0xFFFFFF); }
    else if (id == W_FILES) { gfx_rrect(x+9,y+15,30,22,4,0xFFFFFF); gfx_rrect(x+9,y+11,14,7,3,0xFEF08A); }
    else if (id == W_NOTES) { gfx_rrect(x+12,y+9,24,30,3,0xFFFFFF); gfx_rect(x+16,y+16,16,2,0x0EA5E9); gfx_rect(x+16,y+22,16,2,0x64748B); gfx_rect(x+16,y+28,11,2,0x64748B); }
    else if (id == W_CALC)  { gfx_rrect(x+11,y+9,26,10,2,0x0F172A); gfx_rect(x+12,y+23,10,7,0xFFFFFF); gfx_rect(x+26,y+23,10,7,0xFACC15); gfx_rect(x+12,y+33,24,6,0xFFFFFF); }
    else if (id == W_SET)   { gfx_ring(x+24,y+24,13,8,0xF8FAFC); gfx_circle(x+24,y+24,4,0xF8FAFC); }
}

/* Tiklanabilir Link Destekli HTML Ayristirici & Cizici */
static void render_html_doc(int x, int y, int w, int h, const char *html) {
    web_link_cnt = 0;
    int cy = y + 10 - web_scroll * 24;
    int max_c = (w - 36) / 8; if (max_c > 110) max_c = 110;
    const char *p = html;
    int in_skip = 0, mode = 0;
    char cur_href[96]; cur_href[0] = 0;
    char buf[120]; int bl = 0;

    while (*p) {
        if (*p == '<') {
            if (bl > 0) {
                buf[bl] = 0;
                if (cy >= y + 4 && cy < y + h - 18) {
                    if (mode == 1) { gfx_text2x(x+16, cy, buf, 0x38BDF8); cy += 24; }
                    else if (mode == 2) {
                        int lw = bl * 8;
                        int hov = (mx>=x+16 && mx<=x+16+lw && my>=cy-2 && my<=cy+12);
                        uint32_t lc = hov ? 0x38BDF8 : 0x60A5FA;
                        gfx_text(x+16, cy, buf, lc);
                        gfx_rect(x+16, cy+10, lw, 1, lc);
                        if (web_link_cnt < MAX_LINKS && cur_href[0]) {
                            WebLink *wl = &web_links[web_link_cnt++];
                            wl->x=x+16; wl->y=cy-2; wl->w=lw; wl->h=14;
                            str_cpy(wl->href, cur_href, 96);
                        }
                        cy += 16;
                    } else if (mode == 3) {
                        gfx_circle(x+20, cy+4, 2, 0x4ADE80);
                        gfx_text(x+28, cy, buf, 0xE2E8F0);
                        cy += 16;
                    } else { gfx_text(x+16, cy, buf, 0xE2E8F0); cy += 15; }
                } else { cy += (mode==1)?24:15; }
                bl = 0;
            }
            char tag[16]; int tl = 0; p++;
            while (*p && *p != '>' && *p != ' ' && tl < 15) {
                char c = *p++; if (c>='A'&&c<='Z') c += 32;
                tag[tl++] = c;
            }
            tag[tl] = 0;

            /* <a href="..."> yakala */
            if (str_eq(tag, "a")) {
                cur_href[0] = 0;
                const char *q = p;
                while (*q && *q != '>') {
                    if ((q[0]=='h'||q[0]=='H') && (q[1]=='r'||q[1]=='R') && (q[2]=='e'||q[2]=='E') && (q[3]=='f'||q[3]=='F') && q[4]=='=') {
                        q += 5;
                        char qu = (*q=='"' || *q=='\'') ? *q++ : 0;
                        int hi = 0;
                        while (*q && *q != '>' && (qu ? (*q != qu) : (*q != ' ')) && hi < 94) cur_href[hi++] = *q++;
                        cur_href[hi] = 0;
                        break;
                    }
                    q++;
                }
                mode = 2;
            }
            while (*p && *p != '>') p++;
            if (*p == '>') p++;

            if (str_eq(tag,"script")||str_eq(tag,"style")||str_eq(tag,"head")) in_skip = 1;
            else if (str_eq(tag,"/script")||str_eq(tag,"/style")||str_eq(tag,"/head")) in_skip = 0;
            else if (str_eq(tag,"h1")||str_eq(tag,"h2")||str_eq(tag,"title")) mode = 1;
            else if (str_eq(tag,"li")) mode = 3;
            else if (str_eq(tag,"/h1")||str_eq(tag,"/h2")||str_eq(tag,"/title")||str_eq(tag,"/a")||str_eq(tag,"/li")) mode = 0;
            else if (str_eq(tag,"br")||str_eq(tag,"p")) cy += 5;
            continue;
        }
        if (!in_skip) {
            char c = *p;
            if (c=='\r'||c=='\t'||c=='\n') c=' ';
            if (c >= 32) {
                if (!(c==' ' && (bl==0 || buf[bl-1]==' '))) {
                    buf[bl++] = c;
                    int lim = (mode==1) ? (max_c/2) : max_c;
                    if (bl >= lim) {
                        buf[bl]=0;
                        if (cy >= y+4 && cy < y+h-18) {
                            if (mode==1) gfx_text2x(x+16, cy, buf, 0x38BDF8);
                            else gfx_text(x+16, cy, buf, mode==2?0x60A5FA:0xE2E8F0);
                        }
                        cy += (mode==1)?22:14; bl=0;
                    }
                }
            }
        }
        p++;
    }
    if (bl > 0 && cy >= y+4 && cy < y+h-18) { buf[bl]=0; gfx_text(x+16, cy, buf, 0xE2E8F0); }
}

static void draw_win(int id) {
    Win *w = &wins[id];
    int is_top = (id == top_win);
    int rad = w->maxd ? 0 : 12;
    if (!w->maxd) gfx_rrect_a(w->x+8, w->y+10, w->w, w->h, rad, 0x000000, is_top ? 115 : 65);
    gfx_rrect(w->x, w->y, w->w, w->h, rad, 0x1E1E24);
    if (!w->maxd) gfx_border(w->x, w->y, w->w, w->h, is_top ? 0x3E3E4C : 0x2A2A34);
    gfx_rrect(w->x, w->y, w->w, 36, rad, is_top ? 0x2C2C34 : 0x24242C);
    gfx_rect(w->x, w->y+26, w->w, 10, is_top ? 0x2C2C34 : 0x24242C);
    gfx_rect(w->x, w->y+36, w->w, 1, 0x141418);

    int tx = w->x + (w->w - str_len(w->title)*8)/2; if (tx < w->x+14) tx = w->x+14;
    gfx_text(tx, w->y+14, w->title, is_top ? 0xFFFFFF : 0x94A3B8);

    int cy = w->y + 18;
    int bx1 = w->x+w->w-68, bx2 = w->x+w->w-44, bx3 = w->x+w->w-20;
    gfx_circle(bx1, cy, 9, (mx>=bx1-9&&mx<=bx1+9&&my>=cy-9&&my<=cy+9)?0x64748B:0x3E3E48);
    gfx_rect(bx1-4, cy, 9, 2, 0xFFFFFF);
    gfx_circle(bx2, cy, 9, (mx>=bx2-9&&mx<=bx2+9&&my>=cy-9&&my<=cy+9)?0x3584E4:0x3E3E48);
    gfx_border(bx2-4, cy-4, 9, 9, 0xFFFFFF);
    gfx_circle(bx3, cy, 9, (mx>=bx3-9&&mx<=bx3+9&&my>=cy-9&&my<=cy+9)?0xE01B24:0x3E3E48);
    gfx_text(bx3-4, cy-4, "x", 0xFFFFFF);

    if (id == W_TERM) {
        gfx_rrect(w->x+10, w->y+44, w->w-20, w->h-54, 8, 0x11131A);
        int max_r = (w->h - 90) / 15;
        int start = (t_cnt > max_r) ? (t_cnt - max_r) : 0;
        for (int i=start; i<t_cnt; i++) gfx_text(w->x+18, w->y+52+(i-start)*15, t_lines[i], t_cols[i]);
        int py = w->y + 52 + (t_cnt - start) * 15;
        gfx_text(w->x+18, py, "wos:~$ ", 0x4ADE80);
        gfx_text(w->x+74, py, cmd_buf, 0xFFFFFF);
        if (is_top) gfx_rect(w->x+74+cmd_len*8, py, 7, 10, 0xA855F7);
    } else if (id == W_WEB) {
        gfx_rrect(w->x+12, w->y+44, 28, 28, 6, 0x2E2E3A); gfx_text(w->x+22, w->y+54, "<", 0xFFFFFF);
        gfx_rrect(w->x+44, w->y+44, 28, 28, 6, 0x2E2E3A); gfx_text(w->x+54, w->y+54, "R", 0x38BDF8);
        gfx_rrect(w->x+76, w->y+44, 28, 28, 6, 0x2E2E3A); gfx_text(w->x+86, w->y+54, "H", 0x4ADE80);

        gfx_rrect(w->x+110, w->y+44, w->w-190, 28, 8, 0x14141A);
        if (web_focus && is_top) gfx_border(w->x+110, w->y+44, w->w-190, 28, 0x3584E4);
        gfx_text(w->x+118, w->y+54, web_url, 0xFFFFFF);
        gfx_rrect(w->x+w->w-74, w->y+44, 62, 28, 8, 0x3584E4);
        gfx_text(w->x+w->w-54, w->y+54, "Git", 0xFFFFFF);

        const char *bm[4] = {"Ana Sayfa","Yerel HTML","info.cern.ch","example.com"};
        for (int i=0;i<4;i++) {
            gfx_rrect(w->x+12+i*122, w->y+78, 114, 22, 6, 0x2E2E3A);
            gfx_text(w->x+20+i*122, w->y+85, bm[i], 0xCBD5E1);
        }
        gfx_rrect(w->x+w->w-62, w->y+78, 24, 22, 5, 0x2E2E3A); gfx_text(w->x+w->w-54, w->y+85, "^", 0xFFFFFF);
        gfx_rrect(w->x+w->w-34, w->y+78, 24, 22, 5, 0x2E2E3A); gfx_text(w->x+w->w-26, w->y+85, "v", 0xFFFFFF);

        int bx=w->x+12, by=w->y+106, bw=w->w-24, bh=w->h-118;
        gfx_rrect(bx, by, bw, bh, 8, 0x14161E);
        if (str_eq(web_url,"wos://home")) {
            render_html_doc(bx, by, bw, bh,
                "<h1>WOS WEB</h1><p>Tiklanabilir linkli 64-bit HTTP Tarayici (Port 80).</p>"
                "<p>Hizli Baglantilar:</p>"
                "<a href=\"http://info.cern.ch\">http://info.cern.ch (Ilk Web Sitesi)</a><br>"
                "<a href=\"http://example.com\">http://example.com</a><br>"
                "<a href=\"wos://local\">wos://local (RAMFS wos.html)</a>");
        } else if (str_eq(web_url,"wos://local")) {
            int fi = fs_find("wos.html");
            if (fi >= 0) render_html_doc(bx, by, bw, bh, ramfs[fi].data);
        } else {
            char st[84] = "IP: ", nb[8];
            for(int i=0;i<4;i++){ u32_to_str(resolved_ip[i],nb); str_cat(st,nb); if(i<3) str_cat(st,"."); }
            str_cat(st, "  |  ");
            str_cat(st, net_busy ? "Yukleniyor..." : (http_status_line[0]?http_status_line:"Hazir"));
            gfx_rect(bx, by, bw, 22, 0x1E2230);
            gfx_text(bx+10, by+7, st, net_busy ? 0x38BDF8 : 0xFACC15);
            if (http_raw_len > 0) render_html_doc(bx, by+24, bw, bh-24, http_raw_html);
        }
    } else if (id == W_FILES) {
        gfx_rrect(w->x+14, w->y+46, 120, 28, 8, 0x3584E4);
        gfx_text(w->x+24, w->y+56, "+ Yeni Dosya", 0xFFFFFF);
        gfx_text(w->x+148, w->y+56, "Dosyaya tikla: Ac | Ad: Yeniden Adlandir", 0x94A3B8);
        int row=0;
        for (int i=0;i<MAX_FILES;i++) if (ramfs[i].used && row<9) {
            int ry = w->y + 86 + row * 32;
            gfx_rrect(w->x+14, ry, w->w-170, 26, 6, (rename_idx==i)?0x1E3A5F:0x2C2C38);
            if (rename_idx == i) {
                gfx_border(w->x+14, ry, w->w-170, 26, 0x38BDF8);
                gfx_text(w->x+24, ry+9, rename_buf, 0xFFFFFF);
                gfx_rect(w->x+24+rename_len*8, ry+8, 7, 10, 0x38BDF8);
            } else {
                char ln[48]="", nb[10]; u32_to_str((uint32_t)ramfs[i].len, nb);
                str_cat(ln, ramfs[i].name); str_cat(ln, "  ("); str_cat(ln, nb); str_cat(ln, " B)");
                gfx_text(w->x+24, ry+9, ln, 0xFFFFFF);
            }
            gfx_rrect(w->x+w->w-148, ry, 68, 26, 6, 0x3584E4);
            gfx_text(w->x+w->w-138, ry+9, (rename_idx==i)?"Kaydet":"Ad Deg.", 0xFFFFFF);
            gfx_rrect(w->x+w->w-74, ry, 60, 26, 6, 0xC01C28);
            gfx_text(w->x+w->w-56, ry+9, "Sil", 0xFFFFFF);
            row++;
        }
    } else if (id == W_NOTES) {
        gfx_rrect(w->x+12, w->y+44, w->w-24, w->h-82, 8, 0x14161E);
        RamFile *f = &ramfs[edit_idx];
        int cx2=w->x+20, cy2=w->y+54;
        for (int i=0;i<f->len;i++) {
            if (f->data[i]=='\n') { cx2=w->x+20; cy2+=14; }
            else { char b[2]={f->data[i],0}; gfx_text(cx2,cy2,b,0xFFFFFF); cx2+=8; if(cx2>w->x+w->w-28){cx2=w->x+20;cy2+=14;} }
        }
        gfx_rect(cx2, cy2, 7, 10, 0x3584E4);
        gfx_text(w->x+16, w->y+w->h-24, f->name, 0x94A3B8);
    } else if (id == W_CALC) {
        gfx_rrect(w->x+16, w->y+48, 268, 44, 8, 0x14161E);
        gfx_text2x(w->x+26, w->y+62, calc_disp, 0x4ADE80);
        const char *k[16]={"7","8","9","/","4","5","6","*","1","2","3","-","C","0","=","+"};
        for (int r=0;r<4;r++) for (int c=0;c<4;c++) {
            int bx=w->x+16+c*69, by=w->y+106+r*58;
            gfx_rrect(bx,by,61,50,8,(r==3&&c==2)?0x3584E4:((c==3||(r==3&&c==0))?0x3D3D48:0x2E2E38));
            gfx_text2x(bx+22,by+17,k[r*4+c],0xFFFFFF);
        }
    } else if (id == W_SET) {
        gfx_text(w->x+20, w->y+52, "Duvar Kagidi Temasi:", 0xFACC15);
        gfx_rrect(w->x+20,  w->y+74, 134, 32, 8, wp_theme==0?0x7C3AED:0x3D3D48); gfx_text(w->x+56,  w->y+86, "WOS Mor", 0xFFFFFF);
        gfx_rrect(w->x+168, w->y+74, 134, 32, 8, wp_theme==1?0x2563EB:0x3D3D48); gfx_text(w->x+206, w->y+86, "Okyanus", 0xFFFFFF);
        gfx_rrect(w->x+316, w->y+74, 134, 32, 8, wp_theme==2?0x10B981:0x3D3D48); gfx_text(w->x+358, w->y+86, "Zumrut", 0xFFFFFF);

        gfx_text(w->x+20, w->y+122, "Klavye Duzeni:", 0xFACC15);
        gfx_rrect(w->x+20,  w->y+144, 206, 32, 8, kb_tr?0x3584E4:0x3D3D48);  gfx_text(w->x+86,  w->y+156, "Turkce Q", 0xFFFFFF);
        gfx_rrect(w->x+244, w->y+144, 206, 32, 8, !kb_tr?0x3584E4:0x3D3D48); gfx_text(w->x+298, w->y+156, "Ingilizce US", 0xFFFFFF);

        gfx_rrect(w->x+20,  w->y+190, 224, 32, 8, 0x454552); gfx_text(w->x+38, w->y+202, "Simge Slotlarini Sifirla", 0xFFFFFF);

        /* Sistem ve Surum Karti */
        gfx_rrect(w->x+20, w->y+240, w->w-40, 148, 10, 0x14161E);
        gfx_border(w->x+20, w->y+240, w->w-40, 148, 0x3584E4);
        gfx_text(w->x+34, w->y+254, "Sistem Hakkinda", 0x38BDF8);
        gfx_text(w->x+34, w->y+278, "Surum   : WOS 0.0.1 Beta Final", 0xFFFFFF);
        gfx_text(w->x+34, w->y+298, "Mimari  : 64-bit x86_64 Long Mode (C + ASM)", 0xCBD5E1);
        char cb[62]="Islemci : "; str_cat(cb, cpu_brand); cb[52]=0;
        gfx_text(w->x+34, w->y+318, cb, 0x4ADE80);
        char nb[62]="Ag      : "; str_cat(nb, nic_name);
        gfx_text(w->x+34, w->y+338, nb, 0xFACC15);
        gfx_text(w->x+34, w->y+358, "Ekran   : 1024x768 32-bit TrueColor", 0x94A3B8);
    }
}

static void render_all(void) {
    gfx_wallpaper(wp_theme);

    /* WOS Ust Panel */
    gfx_rect(0, 0, fb_w, 30, 0x0E0E12);
    gfx_rrect(6, 4, 108, 22, 8, activities_open ? 0x3584E4 : 0x1E1E26);
    gfx_text(16, 11, "Etkinlikler", 0xFFFFFF);

    char dt[32], d[16], t[16]; get_date(d); get_time(t);
    dt[0]=0; str_cat(dt,d); str_cat(dt,"  "); str_cat(dt,t);
    gfx_text(fb_w/2 - 76, 11, dt, 0xFFFFFF);

    gfx_circle(fb_w-138, 15, 4, nic_found ? (arp_ok ? 0x2EC27E : 0xFACC15) : 0xE01B24);
    gfx_text(fb_w-124, 11, kb_tr ? "TR" : "EN", 0xCBD5E1);
    gfx_rrect(fb_w-94, 4, 86, 22, 6, power_open ? 0x3584E4 : 0x22222C);
    gfx_text(fb_w-82, 11, "Sistem v", 0xFFFFFF);

    /* Masaustu Izgara Simgeleri */
    for (int i=0;i<NUM_WINS;i++) {
        int ix=icons[i].x, iy=icons[i].y;
        if (icons[i].sel) {
            gfx_rrect_a(ix-10, iy-6, 72, 76, 10, 0x3584E4, 115);
            gfx_border(ix-10, iy-6, 72, 76, 0x62A0EA);
        }
        draw_glyph(ix+2, iy, icons[i].app_id);
        int lx = ix + 26 - (str_len(icons[i].label)*8)/2;
        gfx_text(lx+1, iy+55, icons[i].label, 0x000000);
        gfx_text(lx, iy+54, icons[i].label, 0xFFFFFF);
    }

    if (drag_mode == 3) {
        int x1=sel_x1<sel_x2?sel_x1:sel_x2, x2=sel_x1<sel_x2?sel_x2:sel_x1;
        int y1=sel_y1<sel_y2?sel_y1:sel_y2, y2=sel_y1<sel_y2?sel_y2:sel_y1;
        gfx_rect_a(x1,y1,x2-x1,y2-y1,0x3584E4,70);
        gfx_border(x1,y1,x2-x1,y2-y1,0x62A0EA);
    }

    for (int i=0;i<NUM_WINS;i++) { int id=z_order[i]; if (wins[id].open && !wins[id].minz) draw_win(id); }

    if (activities_open) {
        gfx_rect_a(0, 30, fb_w, fb_h-30, 0x090A10, 205);
        gfx_rrect(fb_w/2-170, 64, 340, 36, 18, 0x1E202C);
        gfx_border(fb_w/2-170, 64, 340, 36, 0x3584E4);
        gfx_text(fb_w/2-128, 78, "WOS 0.0.1 Beta Final - Uygulamalar", 0xCBD5E1);
        for (int i=0;i<NUM_WINS;i++) {
            int col = i % 3, row = i / 3;
            int gx = fb_w/2 - 170 + col * 130, gy = 148 + row * 124;
            if (mx>=gx-12 && mx<=gx+76 && my>=gy-10 && my<=gy+80) gfx_rrect_a(gx-12, gy-10, 88, 92, 14, 0x3584E4, 90);
            draw_glyph(gx + 8, gy, i);
            int lx = gx + 32 - (str_len(icons[i].label)*8)/2;
            gfx_text(lx, gy + 58, icons[i].label, 0xFFFFFF);
        }
    }

    /* WOS Yuzen Alt Dock (Hover Yukselme Efekti + Tooltip!) */
    int dw = 364, dx = (fb_w - dw)/2, dy = fb_h - 68;
    gfx_rrect_a(dx, dy, dw, 60, 16, 0x101016, 220);
    const char *tip = 0; int tip_x = 0;
    for (int i=0;i<NUM_WINS;i++) {
        int ix = dx + 14 + i * 57, iy = dy + 4;
        int hov = (mx>=ix && mx<=ix+48 && my>=iy-6 && my<=iy+48);
        if (hov) { iy -= 6; tip = icons[i].label; tip_x = ix; }
        draw_glyph(ix, iy, i);
        if (wins[i].open) gfx_circle(ix+24, dy+55, 2, (i==top_win)?0x3584E4:0xFFFFFF);
    }
    if (tip) {
        int tw = str_len(tip)*8 + 16;
        gfx_rrect(tip_x - 4, dy - 30, tw, 22, 6, 0x121218);
        gfx_text(tip_x + 4, dy - 23, tip, 0xFFFFFF);
    }

    if (power_open) {
        gfx_rrect_a(fb_w-196, 36, 186, 124, 10, 0x000000, 120);
        gfx_rrect(fb_w-200, 32, 186, 124, 10, 0x24242C);
        gfx_rrect(fb_w-190, 42, 166, 30, 6, 0x32323C); gfx_text(fb_w-174, 53, "Terminal Ac", 0xFFFFFF);
        gfx_rrect(fb_w-190, 80, 166, 30, 6, 0x32323C); gfx_text(fb_w-174, 91, "Yeniden Baslat", 0xFACC15);
        gfx_rrect(fb_w-190,118, 166, 30, 6, 0xC01C28); gfx_text(fb_w-174,129, "Sistemi Kapat", 0xFFFFFF);
    }

    draw_mouse();
    gfx_present();
}

static void calc_press(char k) {
    if (k>='0'&&k<='9') { calc_cur=calc_cur*10+(k-'0'); u32_to_str((uint32_t)calc_cur,calc_disp); }
    else if (k=='C') { calc_acc=0; calc_cur=0; calc_op=0; calc_disp[0]='0'; calc_disp[1]=0; }
    else if (k=='+'||k=='-'||k=='*'||k=='/') { calc_acc=calc_cur; calc_cur=0; calc_op=k; }
    else if (k=='=') {
        if (calc_op=='+') calc_cur=calc_acc+calc_cur; else if (calc_op=='-') calc_cur=calc_acc-calc_cur;
        else if (calc_op=='*') calc_cur=calc_acc*calc_cur; else if (calc_op=='/'&&calc_cur) calc_cur=calc_acc/calc_cur;
        calc_op=0;
        if (calc_cur<0){calc_disp[0]='-';u32_to_str((uint32_t)(-calc_cur),calc_disp+1);} else u32_to_str((uint32_t)calc_cur,calc_disp);
    }
}

static void handle_down(void) {
    if (power_open) {
        if (mx>=fb_w-190 && mx<=fb_w-24) {
            if (my>=42&&my<=72) { power_open=0; open_win(W_TERM); return; }
            if (my>=80&&my<=110) sys_reboot();
            if (my>=118&&my<=148) sys_shutdown();
        }
        power_open=0; return;
    }
    if (my <= 30) {
        if (mx <= 116) { activities_open = !activities_open; power_open = 0; return; }
        if (mx >= fb_w-94) { power_open=1; activities_open=0; return; }
        if (mx >= fb_w-128 && mx <= fb_w-98) { kb_tr=!kb_tr; return; }
        return;
    }
    if (activities_open) {
        for (int i=0;i<NUM_WINS;i++) {
            int col = i % 3, row = i / 3;
            int gx = fb_w/2 - 170 + col * 130, gy = 148 + row * 124;
            if (mx>=gx-12 && mx<=gx+76 && my>=gy-10 && my<=gy+80) { open_win(i); return; }
        }
        activities_open = 0; return;
    }
    int dw = 364, dx = (fb_w - dw)/2, dy = fb_h - 68;
    if (my>=dy-6 && my<=dy+60 && mx>=dx && mx<=dx+dw) {
        for (int i=0;i<NUM_WINS;i++) if (mx>=dx+14+i*57 && mx<=dx+62+i*57) {
            if (wins[i].open && !wins[i].minz && top_win == i) min_win(i);
            else open_win(i);
            return;
        }
    }

    for (int zi=NUM_WINS-1; zi>=0; zi--) {
        int id = z_order[zi]; Win *w = &wins[id];
        if (!w->open || w->minz) continue;
        if (mx>=w->x && mx<=w->x+w->w && my>=w->y && my<=w->y+w->h) {
            bring_front(id);
            int cy=w->y+18, bx1=w->x+w->w-68, bx2=w->x+w->w-44, bx3=w->x+w->w-20;
            if (my>=cy-10 && my<=cy+10) {
                if (mx>=bx1-10 && mx<=bx1+10) { min_win(id); return; }
                if (mx>=bx2-10 && mx<=bx2+10) { toggle_max(id); return; }
                if (mx>=bx3-10 && mx<=bx3+10) { close_win(id); return; }
            }
            if (my <= w->y + 36) {
                if (!w->maxd) { drag_mode=1; drag_id=id; drag_ox=mx-w->x; drag_oy=my-w->y; }
                return;
            }
            if (id == W_WEB) {
                if (my>=w->y+44 && my<=w->y+72) {
                    if (mx>=w->x+12 && mx<=w->x+40) { if (web_hpos > 0) web_go(web_hist[web_hpos--], 0); return; }
                    if (mx>=w->x+44 && mx<=w->x+72) { web_go(web_url, 0); return; }
                    if (mx>=w->x+76 && mx<=w->x+104) { web_go("wos://home", 1); return; }
                    web_focus = (mx>=w->x+110 && mx<=w->x+w->w-80);
                    if (mx>=w->x+w->w-74 && mx<=w->x+w->w-12) web_go(web_url, 1);
                    return;
                }
                if (my>=w->y+78 && my<=w->y+100) {
                    const char *u[4]={"wos://home","wos://local","http://info.cern.ch","http://example.com"};
                    for (int i=0;i<4;i++) if (mx>=w->x+12+i*122 && mx<=w->x+126+i*122) web_go(u[i], 1);
                    if (mx>=w->x+w->w-62 && mx<=w->x+w->w-38 && web_scroll > 0) web_scroll--;
                    if (mx>=w->x+w->w-34 && mx<=w->x+w->w-10) web_scroll++;
                    return;
                }
                /* Tiklanabilir Link Kontrolu! */
                for (int i=0;i<web_link_cnt;i++) {
                    WebLink *wl = &web_links[i];
                    if (mx>=wl->x && mx<=wl->x+wl->w && my>=wl->y && my<=wl->y+wl->h) {
                        web_go(wl->href, 1);
                        return;
                    }
                }
            } else if (id == W_FILES) {
                if (mx>=w->x+14 && mx<=w->x+134 && my>=w->y+46 && my<=w->y+74) {
                    char fn[24]="dosya_", nb[8]; int c=1;
                    for(int i=0;i<MAX_FILES;i++) if(ramfs[i].used) c++;
                    u32_to_str((uint32_t)c, nb); str_cat(fn,nb); str_cat(fn,".txt");
                    fs_put(fn, "Yeni dosya icerigi...");
                    return;
                }
                int row=0;
                for (int i=0;i<MAX_FILES;i++) if (ramfs[i].used && row<9) {
                    int ry=w->y+86+row*32;
                    if (my>=ry && my<=ry+26) {
                        if (mx>=w->x+w->w-74) { if(rename_idx==i) rename_idx=-1; ramfs[i].used=0; return; }
                        if (mx>=w->x+w->w-148 && mx<=w->x+w->w-80) {
                            if (rename_idx == i) {
                                if (rename_len > 0) str_cpy(ramfs[i].name, rename_buf, 24);
                                rename_idx = -1;
                            } else {
                                rename_idx = i; str_cpy(rename_buf, ramfs[i].name, 24); rename_len = str_len(rename_buf);
                            }
                            return;
                        }
                        if (rename_idx != i) { edit_idx=i; open_win(W_NOTES); return; }
                    }
                    row++;
                }
            } else if (id == W_CALC) {
                const char k[16]={'7','8','9','/','4','5','6','*','1','2','3','-','C','0','=','+'};
                for (int r=0;r<4;r++) for (int c=0;c<4;c++) {
                    int bx=w->x+16+c*69, by=w->y+106+r*58;
                    if (mx>=bx&&mx<=bx+61&&my>=by&&my<=by+50) calc_press(k[r*4+c]);
                }
            } else if (id == W_SET) {
                if (my>=w->y+74&&my<=w->y+106) {
                    if (mx>=w->x+20&&mx<=w->x+154) wp_theme=0;
                    else if (mx>=w->x+168&&mx<=w->x+302) wp_theme=1;
                    else if (mx>=w->x+316&&mx<=w->x+450) wp_theme=2;
                }
                if (my>=w->y+144&&my<=w->y+176) {
                    if (mx>=w->x+20&&mx<=w->x+226) kb_tr=1; else if (mx>=w->x+244&&mx<=w->x+450) kb_tr=0;
                }
                if (my>=w->y+190&&my<=w->y+222 && mx>=w->x+20&&mx<=w->x+244) icons_reset();
            }
            return;
        }
    }

    for (int i=NUM_WINS-1;i>=0;i--) {
        int ix=icons[i].x, iy=icons[i].y;
        if (mx>=ix-8 && mx<=ix+58 && my>=iy-4 && my<=iy+64) {
            int was = icons[i].sel;
            for (int j=0;j<NUM_WINS;j++) icons[j].sel=0;
            icons[i].sel=1; drag_mode=2; drag_id=i|(was?0x80:0);
            drag_ox=mx-ix; drag_oy=my-iy; drag_sx=mx; drag_sy=my;
            return;
        }
    }
    for (int j=0;j<NUM_WINS;j++) icons[j].sel=0;
    drag_mode=3; sel_x1=sel_x2=mx; sel_y1=sel_y2=my;
}

extern uint8_t __bss_start[], __bss_end[];

void __attribute__((section(".text.boot"))) _start(BootInfo *bi) {
    for (uint8_t *p = __bss_start; p < __bss_end; p++) *p = 0;

    gfx_init(bi);
    kb_tr = 1; mx = fb_w/2; my = fb_h/2;
    str_cpy(web_url, "wos://home", 96); web_len = 10;
    str_cpy(web_hist[0], "wos://home", 96);
    calc_disp[0]='0'; calc_disp[1]=0; rename_idx = -1;

    const char *wt[NUM_WINS] = {"WOS Terminal","WOS Web Tarayici","Dosyalar (RAMFS)","Not Defteri","Hesap Makinesi","WOS Ayarlar"};
    for (int i=0;i<NUM_WINS;i++) {
        z_order[i] = i; wins[i].open = 0; wins[i].minz = 0; wins[i].maxd = 0; wins[i].title = wt[i];
        wins[i].w = (i==W_CALC)?300:(i==W_SET)?480:640;
        wins[i].h = (i==W_CALC)?354:(i==W_SET)?410:440;
        wins[i].x = 180 + (i * 22); wins[i].y = 50 + (i * 18);
    }

    read_cpuid();
    boot_sec = rtc_secs();
    fs_init();
    icons_reset();
    ps2_init_mouse();
    pci_net_init();

    /* Gercek 2.4 Saniyelik PIT Zamanlamali Acilis Animasyonu */
    gfx_boot_splash();

    term_print("WOS 0.0.1 Beta Final (64-bit) hazir!", 0xC084FC);
    term_print("Komutlar: help, time, date, uptime, mv, ls, cat, neofetch, shutdown", 0x94A3B8);

    int dirty = 1; uint32_t tick = 0;
    for (;;) {
        if (net_step()) dirty = 1;
        int moved = 0;
        uint8_t ch = ps2_poll(&moved);
        if (moved) {
            if (drag_mode == 1) {
                wins[drag_id].x = mx - drag_ox; wins[drag_id].y = my - drag_oy;
                if (wins[drag_id].y < 31) wins[drag_id].y = 31;
            } else if (drag_mode == 2) {
                int id = drag_id & 0x7F;
                icons[id].x = mx - drag_ox; icons[id].y = my - drag_oy;
            } else if (drag_mode == 3) {
                sel_x2 = mx; sel_y2 = my;
                int x1=sel_x1<sel_x2?sel_x1:sel_x2, x2=sel_x1<sel_x2?sel_x2:sel_x1;
                int y1=sel_y1<sel_y2?sel_y1:sel_y2, y2=sel_y1<sel_y2?sel_y2:sel_y1;
                for (int i=0;i<NUM_WINS;i++) {
                    int cx=icons[i].x+24, cy=icons[i].y+24;
                    icons[i].sel = (cx>=x1&&cx<=x2&&cy>=y1&&cy<=y2);
                }
            }
            dirty = 1;
        }
        int down = (mbtn&1) && !(mprev&1);
        int up   = !(mbtn&1) && (mprev&1);
        mprev = mbtn;
        if (down) { handle_down(); dirty = 1; }
        if (up) {
            if (drag_mode == 2) {
                int id = drag_id & 0x7F;
                int dx = mx - drag_sx, dy = my - drag_sy;
                if ((drag_id & 0x80) && dx*dx + dy*dy < 25) open_win(icons[id].app_id);
                else snap_icon(id);
            }
            drag_mode = 0; dirty = 1;
        }
        if (ch) {
            dirty = 1;
            if (ch == 27) {
                if (rename_idx >= 0) rename_idx = -1;
                else if (activities_open) activities_open = 0;
                else if (power_open) power_open = 0;
                else if (top_win >= 0) close_win(top_win);
            } else if (top_win == W_FILES && rename_idx >= 0) {
                if (ch==13) { if (rename_len>0) str_cpy(ramfs[rename_idx].name, rename_buf, 24); rename_idx=-1; }
                else if (ch==8) { if (rename_len>0) rename_buf[--rename_len]=0; }
                else if (ch>=32 && rename_len<22) { rename_buf[rename_len++]=(char)ch; rename_buf[rename_len]=0; }
            } else if (top_win == W_TERM) {
                if (ch==13) {
                    cmd_buf[cmd_len]=0; char ec[80]="wos:~$ "; str_cat(ec,cmd_buf);
                    term_print(ec,0x94A3B8); exec_cmd(cmd_buf); cmd_len=0; cmd_buf[0]=0;
                } else if (ch==8) { if(cmd_len>0) cmd_buf[--cmd_len]=0; }
                else if (ch>=32 && cmd_len<58) { cmd_buf[cmd_len++]=(char)ch; cmd_buf[cmd_len]=0; }
            } else if (top_win == W_WEB && web_focus) {
                if (ch==13) web_go(web_url, 1);
                else if (ch==8) { if(web_len>0) web_url[--web_len]=0; }
                else if (ch>=32 && web_len<90) { web_url[web_len++]=(char)ch; web_url[web_len]=0; }
            } else if (top_win == W_NOTES) {
                RamFile *f = &ramfs[edit_idx];
                if (ch==8) { if(f->len>0) f->data[--f->len]=0; }
                else if (ch==13 && f->len<MAX_FSIZE-2) { f->data[f->len++]='\n'; f->data[f->len]=0; }
                else if (ch>=32 && f->len<MAX_FSIZE-2) { f->data[f->len++]=(char)ch; f->data[f->len]=0; }
            }
        }
        if (++tick > 350000) { tick = 0; dirty = 1; }
        if (dirty) { dirty = 0; render_all(); }
    }
}
