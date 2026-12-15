/* =====================================================================
 *  NEXORA OS  v1.0  -  kernel.c
 *  32-bit protected mode, VESA linear framebuffer, no libc.
 *  Flow:  dark-cyan (5s) -> logo fade + loading bar (4s) -> lock screen
 *         -> password -> loading (5s) -> desktop
 * ===================================================================== */
typedef unsigned char  u8;
typedef signed char    s8;
typedef unsigned short u16;
typedef short          s16;
typedef unsigned int   u32;
typedef int            s32;

/* ---------------- settings you can change ---------------- */
#define NEXORA_PASSWORD  "11223344"
#define USER_NAME        "Nexora User"
#define TZ_OFFSET_MIN    0          /* e.g. Pakistan = +300 if the PC clock is in UTC */
#define TEAL_COLOR       0x001A20   /* very dark cyan (startup screen) */

/* ======================================================================
 *  PLATFORM LAYER  (real hardware  /  host simulator for testing)
 * ====================================================================== */
extern const u8 logo_bin[], font0_bin[], font1_bin[], font2_bin[];

static int  W, H;
static u32 *BACK, *WALL, *SCR, *WALL_D, *WALL_N;   /* WALL = wallpaper in use, _D desert, _N night city */
static u32 gl_fill = 118, gl_edge = 54;            /* glass transparency (lower = more transparent) */
static int snake_hi;                               /* best Snake score, kept in the settings sector */
static int wp_choice;                              /* 0 night, 1 desert, 2.. photo wallpapers */
static int nwp;                                    /* photo wallpapers found on the disk (walls.bin) */
static u32 *WALL_P, *THUMBS, *AN;                       /* WALL_P = photo wallpaper, THUMBS = settings previews */
static int pf_ok, pf_vis;                          /* hardware page flip (QEMU std VGA) */
static u32 *TMP;                                   /* off-screen buffer for smooth transitions */
static int glass_lvl = 2, show_w = 1, clock24;      /* taskbar controls */
static const u8 GLA[5] = { 90, 120, 150, 190, 225 };  /* glass opacity levels */
static int show_names = 1, autolock_lvl, reset_armed, wp_ver = 1;
static u32 last_input, disk_mb, wpw = 800, wph = 450;
static char wpn[8][20];
static const u8 ALK[5] = { 0, 1, 5, 10, 30 };             /* auto-lock minutes */
static u32 pf_redraw;                              /* last partial redraw time in ms (F3 overlay) */
static int cur_level = 3;                          /* cursor size 0..4 (Settings) */
static int accent, anim_lvl = 2, accel_on = 1, set_tab, set_edit, edn, save_state;
static const char *set_msg = "";
static int tz_idx = 3, kb_rate = 1, kb_delay = 1, win_theme, win_glass, autooff_lvl;   /* time zone, keyboard repeat, window style, auto shut down */
static const u32 THB[4] = { 0x08161C, 0x10141A, 0x0A1124, 0x180E20 };               /* window background tints */
struct tz_ { short m; const char *n; };
static const struct tz_ TZS[16] = { { -480, "-8 Seattle" }, { -300, "-5 New York" }, { -180, "-3 Sao Paulo" }, { 0, "+0 London" },
    { 60, "+1 Paris" }, { 120, "+2 Cairo" }, { 180, "+3 Riyadh" }, { 240, "+4 Dubai" },
    { 300, "+5 Karachi" }, { 330, "+5:30 Delhi" }, { 360, "+6 Dhaka" }, { 420, "+7 Bangkok" },
    { 480, "+8 Singapore" }, { 540, "+9 Tokyo" }, { 600, "+10 Sydney" }, { 720, "+12 Auckland" } };
static const u8 ALO[5] = { 0, 15, 30, 60, 120 };                                      /* auto shut down minutes */
static void power_off(void);
static char uname[24] = "Nexora User", upass[24] = "11223344", edbuf[24];
static const u32 ACC1[6] = { 0x2FD8D0, 0x4C8DFF, 0xA970FF, 0xFF5FA2, 0x5BE08A, 0xFFA23A };   /* accent colours */
static const u32 ACC2[6] = { 0x4FE3DC, 0x7FB0FF, 0xC9A4FF, 0xFF9CC6, 0x8CF0B0, 0xFFC46B };   /* matching glass edges */
static const u8  ANM[4]  = { 0, 60, 100, 160 };                                             /* animation speed: off / fast / normal / slow (%) */
static int mspeed = 3;                             /* mouse speed level 0..4 */
static const u8 MSP[5] = { 2, 3, 4, 6, 8 };        /* speed multiplier x2: 1x 1.5x 2x 3x 4x */

/* ---- mouse state (shared) ---- */
static int mx, my;            /* cursor position            */
static int mbtn;              /* bit0 left, bit1 right, bit2 middle */
static int mclick;            /* set to 1 on a new left click        */
static int mcyc;              /* position inside 3-byte packet       */
static u8  mpk[3];

#ifdef HOST
  extern void host_init(int *w, int *h);
  extern void host_put_row(int y, int x, const u32 *s, int n);
  extern u32  host_ms(void);
  extern void host_advance(u32 ms);
  extern int  host_key(void);
  extern void host_rtc(u8 *s, u8 *m, u8 *h, u8 *d, u8 *mo, u8 *y);
  extern void host_snap(const char *name);
  extern void host_cpu(char *out);
  extern void host_rtc_set(int y, int mo, int d, int h, int m);
  #include <string.h>
  #define SNAP(n) host_snap(n)
  static void plat_init(void) {
      host_init(&W, &H);
      BACK = (u32 *)__builtin_malloc((unsigned)W * H * 4);
      WALL_D = (u32 *)__builtin_malloc((unsigned)W * H * 4);
      WALL_N = (u32 *)__builtin_malloc((unsigned)W * H * 4);
      SCR  = (u32 *)__builtin_malloc((unsigned)W * H * 4);
      TMP = (u32 *)__builtin_malloc((unsigned)W * H * 4);
      AN = (u32 *)__builtin_malloc(2100000u * 4);
      WALL_P = (u32 *)__builtin_malloc((unsigned)W * H * 4);
      THUMBS = (u32 *)__builtin_malloc(9 * 128 * 72 * 4);
      WALL = WALL_D; mx = W / 2; my = H / 2;
  }
  static u32  ms_now(void)            { return host_ms(); }
  static void put_row(int y, int x, const u32 *s, int n) { host_put_row(y, x, s, n); }
  extern int host_mouse(int *x, int *y, int *b);
  static int  plat_key(void) {
      int x, y, b;
      if (host_mouse(&x, &y, &b)) { mx = x; my = y; if ((b & 1) && !(mbtn & 1)) mclick = 1; mbtn = b; }
      return host_key();
  }
  static void plat_wait(u32 ms)       { host_advance(ms); }
  static void mouse_reset(void)       { }
  static void mouse_drain(void)       { }
  extern int host_ata(unsigned lba, unsigned n, unsigned char *dst);
  static int  ata_read(u32 lba, u32 n, u8 *dst) { return host_ata(lba, n, dst); }
  extern int host_ata_write(unsigned lba, const unsigned char *src);
  static int  ata_write(u32 lba, const u8 *src) { return host_ata_write(lba, src); }
  static u32  ata_identify_mb(void)   { return 128; }
  extern unsigned host_fs_sectors(void);
  extern int host_fs_rd(unsigned lba, unsigned n, void *dst);
  extern int host_fs_wr(unsigned lba, unsigned n, const void *src);
  static u32 fs_hw_sectors(void) { return host_fs_sectors(); }
  static int fs_hw_rd(u32 lba, u32 n, void *dst) { return host_fs_rd(lba, n, dst); }
  static int fs_hw_wr(u32 lba, u32 n, const void *src) { return host_fs_wr(lba, n, src); }
  static void plat_blit_page(const u32 *s, int p) { (void)s; (void)p; }
  static void plat_flip(int p)        { (void)p; }
  static u32 *plat_page(int p)        { (void)p; return 0; }
#else
  #define SNAP(n) ((void)0)

  struct bootinfo { u32 fb, pitch, width, height, bpp, redpos; };
  static u8 *fb_base, *fb_wr;                         /* fb_wr = page that put_row() writes to */
  static u32 fb_pitch, fb_bpp, fb_swap;
  static u32 cyc_per_ms, tsc_lo0, tsc_hi0;

  void *memcpy(void *d, const void *s, unsigned n) {
      void *r = d; unsigned q = n >> 2;
      __asm__ volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(q) : : "memory");
      n &= 3;
      __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
      return r;
  }
  void *memset(void *d, int c, unsigned n) {
      void *r = d;
      __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
      return r;
  }
  static inline void outb(u16 p, u8 v) { __asm__ volatile("outb %0,%1" : : "a"(v), "Nd"(p)); }
  static inline u8   inb(u16 p)        { u8 v; __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
  static inline void rdtsc(u32 *lo, u32 *hi) { __asm__ volatile("rdtsc" : "=a"(*lo), "=d"(*hi)); }

  static void time_init(void) {
      u32 l0, h0, l1, h1, guard = 0x20000000;
      outb(0x61, (inb(0x61) & 0xFC) | 0x01);          /* PIT ch2 gate on, speaker off */
      outb(0x43, 0xB0);                               /* ch2, lobyte/hibyte, mode 0   */
      outb(0x42, 59659 & 0xFF); outb(0x42, 59659 >> 8);   /* ~50 ms */
      rdtsc(&l0, &h0);
      while (!(inb(0x61) & 0x20) && --guard) { }
      rdtsc(&l1, &h1);
      cyc_per_ms = (l1 - l0) / 50;
      if (cyc_per_ms < 1000) cyc_per_ms = 1000000;    /* sane fallback */
      tsc_lo0 = l1; tsc_hi0 = h1;
  }
  static u32 ms_now(void) {
      u32 lo, hi, q, r;
      rdtsc(&lo, &hi);
      u32 dlo = lo - tsc_lo0;
      u32 dhi = hi - tsc_hi0 - (lo < tsc_lo0);
      if (dhi >= cyc_per_ms) return 0xFFFFFFFFu;
      __asm__("divl %4" : "=a"(q), "=d"(r) : "a"(dlo), "d"(dhi), "r"(cyc_per_ms));
      return q;
  }
  static void plat_wait(u32 ms) { u32 t = ms_now(); while (ms_now() - t < ms) __asm__ volatile("pause"); }

  /* ---------------- PS/2 mouse (polling, no interrupts needed) ---------------- */
  static void ps2_wait_w(void) { int g = 100000; while ((inb(0x64) & 2) && --g) { } }
  static int  ps2_wait_r(void) { int g = 100000; while (!(inb(0x64) & 1) && --g) { } return g > 0; }
  static void ps2_cmd(u8 c)    { ps2_wait_w(); outb(0x64, c); }
  static void ps2_data(u8 d)   { ps2_wait_w(); outb(0x60, d); }
  static void mouse_write(u8 v) {
      ps2_cmd(0xD4); ps2_data(v);
      if (ps2_wait_r()) inb(0x60);                    /* ACK (0xFA) */
  }
  static int mrx, mry;                                /* sub-pixel remainders (smooth 1.5x speed) */
  static void mouse_reset(void) {                     /* drop old bytes, restart packet sync */
      int g = 600;
      while ((inb(0x64) & 1) && g--) inb(0x60);
      mcyc = 0; mbtn = 0; mclick = 0; mrx = mry = 0;
  }
  static void mouse_init(void) {
      u8 cfg; int i;
      ps2_cmd(0xA8);                                  /* enable 2nd PS/2 port (mouse) */
      ps2_cmd(0x20); ps2_wait_r(); cfg = inb(0x60);   /* read controller config */
      cfg &= (u8)~0x20;                               /* mouse clock ON */
      ps2_cmd(0x60); ps2_data(cfg);
      ps2_cmd(0xD4); ps2_data(0xFF);                  /* mouse reset -> FA AA 00 */
      for (i = 0; i < 3; i++) if (ps2_wait_r()) inb(0x60);
      mouse_write(0xF6);                              /* defaults */
      mouse_write(0xF3); mouse_write(200);            /* 200 reports per second = smoother */
      mouse_write(0xF4);                              /* enable data reporting */
      mx = W / 2; my = H / 2; mouse_reset();
  }
  /* called for every byte that comes from the mouse */
  static void mouse_feed(u8 b) {
      if (mcyc == 0 && !(b & 8)) return;              /* first byte must have bit3 set (sync) */              /* first byte must have bit3 set */
      mpk[mcyc++] = b;
      if (mcyc < 3) return;
      mcyc = 0;
      if (mpk[0] & 0xC0) return;                      /* overflow -> ignore packet */
      {
          int dx = mpk[1], dy = mpk[2], nb = mpk[0] & 7;
          if (mpk[0] & 0x10) dx -= 256;
          if (mpk[0] & 0x20) dy -= 256;
          {   /* speed setting + acceleration curve (like macOS / MateBook) */
              int sp = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy), g = 8 + (sp > 3 ? (sp - 3) * 2 : 0);
              if (g > 16) g = 16;
              if (!accel_on) g = 8;
              mrx += dx * MSP[mspeed] * g; mry += dy * MSP[mspeed] * g;
          }
          mx += mrx / 16; my -= mry / 16; mrx %= 16; mry %= 16;
          if (mx < 0) mx = 0;
          if (my < 0) my = 0;
          if (mx > W - 1) mx = W - 1;
          if (my > H - 1) my = H - 1;
          if ((nb & 1) && !(mbtn & 1)) mclick = 1;
          mbtn = nb;
      }
  }

  /* read EVERY waiting mouse byte at once (the 3-byte packets used to pile up while the screen was redrawing) */
  static void mouse_drain(void) {
      int g = 200;
      while (g--) { u8 st = inb(0x64); if (!(st & 1) || !(st & 0x20)) break; mouse_feed(inb(0x60)); }
  }

  /* ---- hardware double buffering (Bochs/QEMU VBE): two pages, flip = tear-free ---- */
  static inline void outw(u16 p, u16 v) { __asm__ volatile("outw %0,%1" : : "a"(v), "Nd"(p)); }
  static inline u16  inw(u16 p)         { u16 v; __asm__ volatile("inw %1,%0" : "=a"(v) : "Nd"(p)); return v; }
  static void dispi_w(u16 i, u16 v) { outw(0x1CE, i); outw(0x1CF, v); }
  static u16  dispi_r(u16 i)        { outw(0x1CE, i); return inw(0x1CF); }
  static void pf_init(void) {
      u16 id = dispi_r(0);
      pf_ok = 0; pf_vis = 0;
      if (id >= 0xB0C4 && id <= 0xB0CF && dispi_r(7) >= (u16)(2 * H) && dispi_r(6) == (u16)W && fb_bpp == 32 && fb_pitch == (u32)W * 4) {
          dispi_w(9, 0); pf_ok = 1;                      /* page 0 visible */
      }
  }
  static void put_row(int y, int x, const u32 *s, int n);
  static void plat_blit_page(const u32 *src, int page) {
      u8 *sv = fb_wr; int y;
      fb_wr = fb_base + (u32)page * (u32)H * fb_pitch;
      for (y = 0; y < H; y++) put_row(y, 0, src + (u32)y * (u32)W, W);
      fb_wr = sv;
  }
  static void plat_flip(int page) { dispi_w(9, page ? (u16)H : 0); pf_vis = page; }
  static u32 *plat_page(int page) { return (fb_bpp == 32 && !fb_swap) ? (u32 *)(fb_base + (u32)page * (u32)H * fb_pitch) : 0; }

  /* ---- ATA PIO (primary master) : used to read the wallpaper pack from the disk image ---- */
  /* writes only ever happen inside a virtual machine (on a real PC the legacy IDE port can be the computer's own disk) */
  static int in_vm(void) {
      u32 a, b, c, d;
      __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
      if (c & 0x80000000u) return 1;                                           /* "running under a hypervisor" bit */
      __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x40000000u), "c"(0));
      return b == 0x54474354u /* TCGT (QEMU software mode) */ || b == 0x4B4D564Bu /* KVMK (QEMU + KVM) */;
  }
  static int ata_read(u32 lba, u32 n, u8 *dst) {
      while (n) {
          u32 c = n > 128 ? 128 : n, k; int g;
          g = 1000000; while ((inb(0x1F7) & 0x80) && --g) { }
          if (!g || inb(0x1F7) == 0xFF) return -1;
          outb(0x1F6, (u8)(0xE0 | ((lba >> 24) & 0x0F)));
          outb(0x1F2, (u8)c); outb(0x1F3, (u8)lba); outb(0x1F4, (u8)(lba >> 8)); outb(0x1F5, (u8)(lba >> 16));
          outb(0x1F7, 0x20);
          for (k = 0; k < c; k++) {
              u32 words = 256;
              inb(0x3F6); inb(0x3F6); inb(0x3F6); inb(0x3F6);
              g = 1000000; while ((inb(0x1F7) & 0x80) && --g) { }
              if (!g) return -1;
              if (inb(0x1F7) & 0x21) return -1;
              if (!(inb(0x1F7) & 0x08)) return -1;
              __asm__ volatile("rep insw" : "+D"(dst), "+c"(words) : "d"((u16)0x1F0) : "memory");
          }
          n -= c; lba += c;
      }
      return 0;
  }

  static int ata_write(u32 lba, const u8 *src) {      /* one sector, used to save the settings */
      u32 words = 256; int g;
      if (!in_vm()) return -1;                        /* SAFETY: see in_vm() */
      g = 1000000; while ((inb(0x1F7) & 0x80) && --g) { }
      if (!g || inb(0x1F7) == 0xFF) return -1;
      outb(0x1F6, (u8)(0xE0 | ((lba >> 24) & 0x0F)));
      outb(0x1F2, 1); outb(0x1F3, (u8)lba); outb(0x1F4, (u8)(lba >> 8)); outb(0x1F5, (u8)(lba >> 16));
      outb(0x1F7, 0x30);
      inb(0x3F6); inb(0x3F6); inb(0x3F6); inb(0x3F6);
      g = 1000000; while ((inb(0x1F7) & 0x80) && --g) { }
      if (!g || !(inb(0x1F7) & 0x08)) return -1;
      __asm__ volatile("rep outsw" : "+S"(src), "+c"(words) : "d"((u16)0x1F0) : "memory");
      g = 1000000; while ((inb(0x1F7) & 0x80) && --g) { }
      outb(0x1F7, 0xE7);                              /* flush cache */
      g = 1000000; while ((inb(0x1F7) & 0x80) && --g) { }
      return (inb(0x1F7) & 0x21) ? -1 : 0;
  }

  static u32 ata_identify_mb(void) {                  /* disk size from the drive itself */
      u16 id[256]; u16 *p = id; u32 words = 256; int g;
      g = 1000000; while ((inb(0x1F7) & 0x80) && --g) { }
      if (!g || inb(0x1F7) == 0xFF) return 0;
      outb(0x1F6, 0xE0); outb(0x1F7, 0xEC);
      inb(0x3F6); inb(0x3F6); inb(0x3F6); inb(0x3F6);
      g = 1000000; while ((inb(0x1F7) & 0x80) && --g) { }
      if (!g || !(inb(0x1F7) & 0x08)) return 0;
      __asm__ volatile("rep insw" : "+D"(p), "+c"(words) : "d"((u16)0x1F0) : "memory");
      return (((u32)id[61] << 16) | id[60]) / 2048u;
  }

  /* ---- data disk = ATA primary SLAVE.  Only inside a virtual machine (on a real PC it could be somebody's own disk). ---- */
  static void ata_dly(void) { inb(0x3F6); inb(0x3F6); inb(0x3F6); inb(0x3F6); }
  static int ata_busy_wait(void) { int g = 1000000; while ((inb(0x1F7) & 0x80) && --g) { } return g != 0; }
  static u32 fs_hw_sectors(void) {
      u16 id[256]; u16 *p = id; u32 words = 256, n; u8 st;
      if (!in_vm()) return 0;
      outb(0x1F6, 0xB0); ata_dly();                      /* select the slave */
      st = inb(0x1F7); if (st == 0 || st == 0xFF || st == 0x7F) return 0;
      if (!ata_busy_wait()) return 0;
      outb(0x1F2, 0); outb(0x1F3, 0); outb(0x1F4, 0); outb(0x1F5, 0); outb(0x1F7, 0xEC); ata_dly();
      st = inb(0x1F7); if (st == 0 || st == 0xFF) return 0;
      if (!ata_busy_wait()) return 0;
      if (inb(0x1F4) || inb(0x1F5)) return 0;            /* ATAPI / SATA signature: not a plain disk */
      if (!(inb(0x1F7) & 0x08) || (inb(0x1F7) & 0x01)) return 0;
      __asm__ volatile("rep insw" : "+D"(p), "+c"(words) : "d"((u16)0x1F0) : "memory");
      n = ((u32)id[61] << 16) | id[60];
      return n > 0x0FFFFFFFu ? 0x0FFFFFFFu : n;
  }
  static int fs_hw_rd(u32 lba, u32 n, void *dstv) {
      u8 *dst = (u8 *)dstv;
      if (!in_vm()) return -1;
      while (n) {
          u32 c = n > 64 ? 64 : n, k;
          if (!ata_busy_wait()) return -1;
          outb(0x1F6, (u8)(0xF0 | ((lba >> 24) & 0x0F))); ata_dly();
          outb(0x1F2, (u8)c); outb(0x1F3, (u8)lba); outb(0x1F4, (u8)(lba >> 8)); outb(0x1F5, (u8)(lba >> 16));
          outb(0x1F7, 0x20);
          for (k = 0; k < c; k++) {
              u32 words = 256;
              ata_dly(); if (!ata_busy_wait()) return -1;
              if (inb(0x1F7) & 0x21) return -1;
              if (!(inb(0x1F7) & 0x08)) return -1;
              __asm__ volatile("rep insw" : "+D"(dst), "+c"(words) : "d"((u16)0x1F0) : "memory");
          }
          n -= c; lba += c;
      }
      return 0;
  }
  static int fs_hw_wr(u32 lba, u32 n, const void *srcv) {
      const u8 *src = (const u8 *)srcv;
      if (!in_vm()) return -1;
      while (n) {
          u32 words = 256;
          if (!ata_busy_wait()) return -1;
          outb(0x1F6, (u8)(0xF0 | ((lba >> 24) & 0x0F))); ata_dly();
          outb(0x1F2, 1); outb(0x1F3, (u8)lba); outb(0x1F4, (u8)(lba >> 8)); outb(0x1F5, (u8)(lba >> 16));
          outb(0x1F7, 0x30); ata_dly();
          if (!ata_busy_wait() || !(inb(0x1F7) & 0x08)) return -1;
          __asm__ volatile("rep outsw" : "+S"(src), "+c"(words) : "d"((u16)0x1F0) : "memory");
          if (!ata_busy_wait()) return -1;
          if (inb(0x1F7) & 0x21) return -1;
          n--; lba++;
      }
      outb(0x1F7, 0xE7); ata_busy_wait();                /* flush the cache */
      return 0;
  }

  static void plat_init(void) {
      struct bootinfo *b = (struct bootinfo *)0x5800;
      W = (int)b->width; H = (int)b->height;
      fb_base = (u8 *)b->fb; fb_wr = fb_base; fb_bpp = b->bpp; fb_pitch = b->pitch;
      if (fb_bpp != 24) fb_bpp = 32;
      if (fb_pitch < (u32)W * (fb_bpp >> 3)) fb_pitch = (u32)W * (fb_bpp >> 3);
      fb_swap = (b->redpos == 0);
      BACK = (u32 *)0x00400000; WALL_D = (u32 *)0x01000000; SCR = (u32 *)0x02000000; WALL_N = (u32 *)0x03000000; TMP = (u32 *)0x04000000; AN = (u32 *)0x07800000; WALL_P = (u32 *)0x05000000; THUMBS = (u32 *)0x06000000; WALL = WALL_D;
      time_init();
      mouse_init();
      pf_init();
  }
  static void put_row(int y, int x, const u32 *s, int n) {
      u8 *d = fb_wr + (u32)y * fb_pitch + (u32)x * (fb_bpp >> 3);
      int i;
      if (fb_bpp == 32 && !fb_swap) {
          __asm__ volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
      } else if (fb_bpp == 32) {
          u32 *dd = (u32 *)d;
          for (i = 0; i < n; i++) { u32 c = s[i]; dd[i] = ((c & 0xFF) << 16) | (c & 0xFF00) | ((c >> 16) & 0xFF); }
      } else {
          for (i = 0; i < n; i++) {
              u32 c = s[i]; u8 r = (u8)(c >> 16), g = (u8)(c >> 8), b = (u8)c;
              if (fb_swap) { d[0] = r; d[1] = g; d[2] = b; } else { d[0] = b; d[1] = g; d[2] = r; }
              d += 3;
          }
      }
  }
  /* ---- keyboard (PS/2 port 0x60, works with USB legacy emulation too) ---- */
  static int plat_key(void) {
      u8 st = inb(0x64);
      if (!(st & 1)) return -1;
      if (st & 0x20) { mouse_feed(inb(0x60)); return -1; }   /* mouse byte */
      return inb(0x60);
  }
#endif

/* ---- keyboard repeat (PS/2 typematic) and PCI network adapter scan ---- */
static const u8 KBR[4] = { 0x14, 0x0B, 0x06, 0x02 };       /* slow / normal / fast / max */
static void kbd_apply(void) {
#ifndef HOST
    u8 v = (u8)((kb_delay << 5) | KBR[kb_rate]); int g;
    for (g = 0; g < 100000 && (inb(0x64) & 2); g++) { }
    outb(0x60, 0xF3);
    for (g = 0; g < 100000 && (inb(0x64) & 2); g++) { }
    outb(0x60, v);
#endif
}
static int pci_net(u32 *vid, u32 *did) {                    /* first network card on the PCI bus */
#ifdef HOST
    *vid = 0x8086; *did = 0x100E; return 1;
#else
    int d, f;
    for (d = 0; d < 32; d++) for (f = 0; f < 8; f++) {
        u32 a = 0x80000000u | ((u32)d << 11) | ((u32)f << 8), id, cls, ht;
        __asm__ volatile("outl %0,%1" : : "a"(a), "Nd"((u16)0xCF8)); __asm__ volatile("inl %1,%0" : "=a"(id) : "Nd"((u16)0xCFC));
        if ((id & 0xFFFF) == 0xFFFF) { if (f == 0) break; continue; }
        a |= 8; __asm__ volatile("outl %0,%1" : : "a"(a), "Nd"((u16)0xCF8)); __asm__ volatile("inl %1,%0" : "=a"(cls) : "Nd"((u16)0xCFC));
        if ((cls >> 24) == 2) { *vid = id & 0xFFFF; *did = id >> 16; return 1; }
        if (f == 0) { a = (a & ~0xFFu) | 0x0C; __asm__ volatile("outl %0,%1" : : "a"(a), "Nd"((u16)0xCF8)); __asm__ volatile("inl %1,%0" : "=a"(ht) : "Nd"((u16)0xCFC)); if (!((ht >> 16) & 0x80)) break; }
    }
    return 0;
#endif
}

/* ======================================================================
 *  small helpers
 * ====================================================================== */
static u32 isqrt(u32 n) {
    u32 r = 0, b = 1u << 30;
    while (b > n) b >>= 2;
    while (b) { if (n >= r + b) { n -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}
/* sine: angle 0..1023 = full circle, result -1024..1024 (Bhaskara approximation) */
static s32 isin(s32 a) {
    int neg = 0; a &= 1023;
    if (a >= 512) { a -= 512; neg = 1; }
    s32 p = a * (512 - a);
    s32 v = (s32)(((u32)p * 16384u) / (u32)(5 * 512 * 512 - 4 * p));
    return neg ? -v : v;
}
static s32 icos(s32 a) { return isin(a + 256); }

static inline u32 mix(u32 a, u32 b, u32 t) {          /* t = 0..256 */
    u32 rb = (((a & 0xFF00FF) * (256 - t) + (b & 0xFF00FF) * t) >> 8) & 0xFF00FF;
    u32 g  = (((a & 0x00FF00) * (256 - t) + (b & 0x00FF00) * t) >> 8) & 0x00FF00;
    return rb | g;
}
static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static int u2s(char *o, u32 v, int minw) {            /* unsigned -> text, zero padded */
    char t[12]; int n = 0, i, k = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n < minw) t[n++] = '0';
    for (i = n - 1; i >= 0; i--) o[k++] = t[i];
    o[k] = 0; return k;
}
static void scat(char *d, const char *s) { while (*d) d++; while ((*d++ = *s++)) { } }

/* ======================================================================
 *  drawing primitives (all draw into the current canvas "cv")
 * ====================================================================== */
static u32 *cv;

static inline void px_blend(int x, int y, u32 col, u32 a) {
    if ((unsigned)x >= (unsigned)W || (unsigned)y >= (unsigned)H || !a) return;
    u32 *p = &cv[y * W + x];
    *p = (a >= 256) ? col : mix(*p, col, a);
}
static void fill_rect(int x, int y, int w, int h, u32 c, u32 a) {
    int x1 = x + w, y1 = y + h, i, j;
    u32 crb, cg, ia;
    if (x < 0) x = 0; if (y < 0) y = 0; if (x1 > W) x1 = W; if (y1 > H) y1 = H;
    if (!a || x1 <= x || y1 <= y) return;
    if (a > 256) a = 256;
    ia = 256 - a; crb = (c & 0xFF00FF) * a; cg = (c & 0x00FF00) * a;
    for (j = y; j < y1; j++) {
        u32 *p = cv + j * W;
        if (a >= 256) for (i = x; i < x1; i++) p[i] = c;
        else for (i = x; i < x1; i++) { u32 q = p[i]; p[i] = ((((q & 0xFF00FF) * ia + crb) >> 8) & 0xFF00FF) | ((((q & 0x00FF00) * ia + cg) >> 8) & 0x00FF00); }
    }
}
static inline u32 cov4(s32 dx4, s32 dy4, s32 r4) {    /* 0..256 anti-aliased coverage */
    s32 d = (s32)isqrt((u32)(dx4 * dx4 + dy4 * dy4));
    s32 c = r4 - d + 2;
    if (c <= 0) return 0;
    if (c >= 4) return 256;
    return (u32)c * 64;
}
static void rrect(int x, int y, int w, int h, int r, u32 col, u32 a) {
    int i, j;
    u32 crb, cg, ia;
    if (!a || w <= 0 || h <= 0) return;
    if (a > 256) a = 256;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    ia = 256 - a; crb = (col & 0xFF00FF) * a; cg = (col & 0x00FF00) * a;
    for (j = 0; j < h; j++) {
        int py = y + j, cornerRow = 0, x0, x1; s32 dy4 = 0; u32 *p;
        if ((unsigned)py >= (unsigned)H) continue;
        if (j < r)          { dy4 = (r - j) * 4 - 2;       cornerRow = 1; }
        else if (j >= h - r){ dy4 = (j - (h - r)) * 4 + 2; cornerRow = 1; }
        x0 = x + (cornerRow ? r : 0); x1 = x + (cornerRow ? w - r : w);      /* straight middle part: fast span */
        if (x0 < 0) x0 = 0; if (x1 > W) x1 = W;
        p = cv + py * W;
        if (a >= 256) for (i = x0; i < x1; i++) p[i] = col;
        else for (i = x0; i < x1; i++) { u32 q = p[i]; p[i] = ((((q & 0xFF00FF) * ia + crb) >> 8) & 0xFF00FF) | ((((q & 0x00FF00) * ia + cg) >> 8) & 0x00FF00); }
        if (cornerRow) {                                                      /* only the round corners need anti-aliasing */
            for (i = 0; i < w; i++) {
                s32 dx4; u32 cc;
                if (i == r && w - 2 * r > 0) { i = w - r - 1; continue; }    /* skip the straight middle */
                if (i >= r && i < w - r) continue;
                dx4 = (i < r) ? (r - i) * 4 - 2 : (i - (w - r)) * 4 + 2;
                cc = cov4(dx4, dy4, r * 4);
                if (!cc) continue;
                px_blend(x + i, py, col, (a * cc) >> 8);
            }
        }
    }
}
/* ring / disc.  ri = 0 -> filled circle.  c2 != c1 gives a diagonal gradient. */
static void disc(int cx, int cy, int ro, int ri, u32 c1, u32 c2, u32 a) {
    int x, y;
    for (y = cy - ro - 1; y <= cy + ro + 1; y++) {
        if ((unsigned)y >= (unsigned)H) continue;
        for (x = cx - ro - 1; x <= cx + ro + 1; x++) {
            if ((unsigned)x >= (unsigned)W) continue;
            s32 dx4 = (x - cx) * 4 + 2, dy4 = (y - cy) * 4 + 2;
            s32 d2 = dx4 * dx4 + dy4 * dy4, o4 = ro * 4;
            u32 cc;
            if (d2 >= (o4 + 3) * (o4 + 3)) continue;
            cc = (d2 <= (o4 - 3) * (o4 - 3)) ? 256 : cov4(dx4, dy4, o4);
            if (ri > 0) {
                s32 i4 = ri * 4; u32 ci;
                if (d2 <= (i4 - 3) * (i4 - 3)) continue;
                ci = (d2 >= (i4 + 3) * (i4 + 3)) ? 0 : cov4(dx4, dy4, i4);
                cc = (cc > ci) ? cc - ci : 0;
            }
            if (!cc) continue;
            u32 col = c1;
            if (c2 != c1) {
                s32 t = ((y - (cy - ro)) * 256 + (x - (cx - ro)) * 128) / (ro * 3 + 1);
                if (t < 0) t = 0; if (t > 256) t = 256;
                col = mix(c1, c2, (u32)t);
            }
            px_blend(x, y, col, (a * cc) >> 8);
        }
    }
}

/* ---------------- text ---------------- */
struct gl { u32 off; u16 w, h; s16 xo, yo; u16 adv, pad; };
#define F_UI    font0_bin    /* 22 px */
#define F_BIG   font1_bin    /* 34 px */
#define F_CLOCK font2_bin    /* 128 px digits */

static int draw_text(const u8 *f, int x, int yb, const char *s, u32 col, u32 a) {
    u32 n = *(const u32 *)f, first = *(const u32 *)(f + 4);
    const struct gl *g = (const struct gl *)(f + 8);
    for (; *s; s++) {
        u32 idx = (u32)(u8)*s - first;
        if (idx >= n) continue;
        const struct gl *q = &g[idx];
        if (q->off) {
            const u8 *bm = f + q->off; int i, j;
            for (j = 0; j < q->h; j++)
                for (i = 0; i < q->w; i++) {
                    u32 al = bm[j * q->w + i];
                    if (!al) continue;
                    al += al >> 7;
                    if (a < 256) al = (al * a) >> 8;
                    px_blend(x + q->xo + i, yb + q->yo + j, col, al);
                }
        }
        x += q->adv;
    }
    return x;
}
static int text_w(const u8 *f, const char *s) {
    u32 n = *(const u32 *)f, first = *(const u32 *)(f + 4);
    const struct gl *g = (const struct gl *)(f + 8); int w = 0;
    for (; *s; s++) { u32 idx = (u32)(u8)*s - first; if (idx < n) w += g[idx].adv; }
    return w;
}
static void text_c(const u8 *f, int cx, int yb, const char *s, u32 col, u32 a) {
    draw_text(f, cx - text_w(f, s) / 2, yb, s, col, a);
}
static void text_sh(const u8 *f, int x, int yb, const char *s, u32 col, u32 a) {
    draw_text(f, x + 1, yb + 2, s, 0x000000, a * 90 / 256);
    draw_text(f, x, yb, s, col, a);
}
static void text_c_sh(const u8 *f, int cx, int yb, const char *s, u32 col, u32 a) {
    text_sh(f, cx - text_w(f, s) / 2, yb, s, col, a);
}

/* ---------------- logo (indexed RGBA, area-averaged scaling) ---------------- */
static void draw_logo(int x, int y, int dw, int dh, u32 a) {
    const u8 *b = logo_bin;
    int sw = *(const u16 *)b, sh = *(const u16 *)(b + 2), i, j, xx, yy;
    const u8 *pal = b + 4, *pix = b + 4 + 1024;
    for (j = 0; j < dh; j++) {
        int sy0 = j * sh / dh, sy1 = (j + 1) * sh / dh; if (sy1 <= sy0) sy1 = sy0 + 1;
        if ((unsigned)(y + j) >= (unsigned)H) continue;
        for (i = 0; i < dw; i++) {
            int sx0 = i * sw / dw, sx1 = (i + 1) * sw / dw; if (sx1 <= sx0) sx1 = sx0 + 1;
            u32 sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0, al, col;
            for (yy = sy0; yy < sy1; yy++)
                for (xx = sx0; xx < sx1; xx++) {
                    const u8 *p = pal + pix[yy * sw + xx] * 4; u32 q = p[3];
                    sr += p[0] * q; sg += p[1] * q; sb += p[2] * q; sa += q; cnt++;
                }
            if (!sa) continue;
            col = ((sr / sa) << 16) | ((sg / sa) << 8) | (sb / sa);
            al = sa / cnt; al += al >> 7; al = (al * a) >> 8;
            px_blend(x + i, y + j, col, al);
        }
    }
}

/* ---------------- present (copy BACK -> screen) ---------------- */
static void present(int x, int y, int w, int h) {
    int x1 = x + w, y1 = y + h, r;
    if (x < 0) x = 0; if (y < 0) y = 0; if (x1 > W) x1 = W; if (y1 > H) y1 = H;
    if (x1 <= x || y1 <= y) return;
    for (r = y; r < y1; r++) put_row(r, x, BACK + r * W + x, x1 - x);
}
static void frame_wait(u32 t0, u32 min_ms) {
    u32 e = ms_now() - t0;
    if (e < min_ms) plat_wait(min_ms - e);
}
static void show_tmp(void) {                         /* TMP -> screen (hidden page + flip when available) */
    int y;
    if (pf_ok) { int tgt = 1 - pf_vis; plat_blit_page(TMP, tgt); plat_flip(tgt); }
    else for (y = 0; y < H; y++) put_row(y, 0, TMP + (u32)y * (u32)W, W);
}
static void present_dip(const u32 *a, u32 t) {       /* picture `a` darkened by t/256 (256 = fully blank) */
    u32 i, n = (u32)W * (u32)H, k = 256 - t, *dst = TMP, *pg = pf_ok ? plat_page(1 - pf_vis) : 0;
    if (pg) dst = pg;                                /* write straight into the hidden video page */
    for (i = 0; i < n; i++) { u32 p = a[i]; dst[i] = ((((p & 0xFF00FF) * k) >> 8) & 0xFF00FF) | ((((p & 0x00FF00) * k) >> 8) & 0x00FF00); }
    if (pg) plat_flip(1 - pf_vis); else show_tmp();
}
static void crossfade_dip(u32 ms) {                  /* SCR (old) -> blank screen -> BACK (new), used for the first boot step */
    u32 t0 = ms_now(), e, ma = ms * 40 / 100, mb = ms - ma;
    while ((e = ms_now() - t0) < ma) {               /* 1) old screen fades to blank */
        u32 f0 = ms_now(), t = e * 256 / ma;
        t = (t * t) >> 8;
        present_dip(SCR, t);
        frame_wait(f0, 16);
    }
    present_dip(SCR, 256); plat_wait(20);            /* 2) a moment of blank screen */
    t0 = ms_now();
    while ((e = ms_now() - t0) < mb) {               /* 3) new screen opens out of the blank */
        u32 f0 = ms_now(), u = 256 - e * 256 / mb;
        u = (u * u) >> 8;
        present_dip(BACK, u);
        frame_wait(f0, 16);
    }
    if (pf_ok) {                                     /* final frame: show it, and end on page 0 */
        int tgt = 1 - pf_vis;
        plat_blit_page(BACK, tgt); plat_flip(tgt);
        if (pf_vis) { plat_blit_page(BACK, 0); plat_flip(0); }
    } else present(0, 0, W, H);
}
static void present_mix(const u32 *a, const u32 *b, u32 t) {   /* a -> b, t/256, straight into the hidden page */
    u32 i, n = (u32)W * (u32)H, ia = 256 - t, *dst = TMP, *pg = pf_ok ? plat_page(1 - pf_vis) : 0;
    if (pg) dst = pg;
    for (i = 0; i < n; i++) {
        u32 pa = a[i], pb = b[i];
        dst[i] = (pa == pb) ? pa : (((((pa & 0xFF00FF) * ia + (pb & 0xFF00FF) * t) >> 8) & 0xFF00FF) | ((((pa & 0x00FF00) * ia + (pb & 0x00FF00) * t) >> 8) & 0x00FF00));
    }
    if (pg) plat_flip(1 - pf_vis); else show_tmp();
}
static void finish_on_page0(void) {                  /* show BACK for good and end on page 0 */
    if (pf_ok) {
        int tgt = 1 - pf_vis;
        plat_blit_page(BACK, tgt); plat_flip(tgt);
        if (pf_vis) { plat_blit_page(BACK, 0); plat_flip(0); }
    } else present(0, 0, W, H);
}
static void crossfade(u32 ms) {                      /* smooth dissolve SCR -> BACK (wallpaper stays, items melt into each other) */
    u32 t0 = ms_now(), e;
    ms = ms * ANM[anim_lvl] / 100;
    if (!ms) { finish_on_page0(); return; }
    while ((e = ms_now() - t0) < ms) {
        u32 f0 = ms_now(), t = e * 256 / ms;
        t = (t * t * (768 - 2 * t)) >> 16;               /* smoothstep: soft start, soft end */
        present_mix(SCR, BACK, t);
        frame_wait(f0, 8);
    }
    finish_on_page0();
}
static void restore(int x, int y, int w, int h) {      /* WALL -> BACK region */
    int x1 = x + w, y1 = y + h, j;
    if (x < 0) x = 0; if (y < 0) y = 0; if (x1 > W) x1 = W; if (y1 > H) y1 = H;
    for (j = y; j < y1; j++) memcpy(BACK + j * W + x, WALL + j * W + x, (unsigned)(x1 - x) * 4);
}

/* ---------------- mouse cursor ---------------- */
#define CUR_W 44
#define CUR_H 60
static const short CPX[7] = { 0, 0, 42, 69, 94, 68, 120 };          /* arrow outline, tenths of a pixel at 100% size */
static const short CPY[7] = { 0, 170, 133, 195, 184, 124, 123 };
static const short CSC[5] = { 120, 150, 180, 230, 300 };            /* size levels in percent */
static u16 cur_a[CUR_W * CUR_H];                    /* alpha 0..256 (outline + fill) */
static u8  cur_g[CUR_W * CUR_H];                    /* grey: 255 = white fill, 0 = black outline */
static int cur_ready, cur_x, cur_y, cur_on;
static u32 cbuf[(CUR_W * 2) * (CUR_H * 2)];
static int in_poly(int px, int py) {                /* even-odd test, coordinates in tenths of a pixel */
    int i, j = 6, c = 0;
    for (i = 0; i < 7; i++) {
        int sc = CSC[cur_level], xi = CPX[i] * sc / 100 + 10, yi = CPY[i] * sc / 100 + 10, xj = CPX[j] * sc / 100 + 10, yj = CPY[j] * sc / 100 + 10;
        if ((yi > py) != (yj > py)) {
            int xint = xi + (py - yi) * (xj - xi) / (yj - yi);
            if (px < xint) c ^= 1;
        }
        j = i;
    }
    return c;
}
static void cursor_build(void) {                    /* smooth arrow with a thin dark outline */
    static u16 fa[CUR_W * CUR_H];
    int x, y, sx, sy, k;
    for (y = 0; y < CUR_H; y++)
        for (x = 0; x < CUR_W; x++) {
            int n = 0;
            for (sy = 0; sy < 4; sy++) for (sx = 0; sx < 4; sx++) n += in_poly(x * 10 + sx * 10 / 4 + 1, y * 10 + sy * 10 / 4 + 1);
            fa[y * CUR_W + x] = (u16)(n * 16);
        }
    for (y = 0; y < CUR_H; y++)
        for (x = 0; x < CUR_W; x++) {
            u32 o = 0, a = fa[y * CUR_W + x]; int dx, dy;
            for (dy = -1; dy <= 1; dy++) for (dx = -1; dx <= 1; dx++) {
                int xx = x + dx, yy = y + dy;
                if (xx >= 0 && xx < CUR_W && yy >= 0 && yy < CUR_H && fa[yy * CUR_W + xx] > o) o = fa[yy * CUR_W + xx];
            }
            k = y * CUR_W + x;
            cur_a[k] = (u16)o;
            cur_g[k] = o ? (u8)(a * 255 / o) : 0;
        }
    cur_ready = 1;
}
/* draws region (x0,y0,w,h) of BACK to the screen with the cursor sprite on top at (cx,cy) */
static void cur_blit(int x0, int y0, int w, int h, int cx, int cy) {
    int i, j;
    if (!cur_ready) cursor_build();
    for (j = 0; j < h; j++) {
        int py = y0 + j, xs = x0 < 0 ? -x0 : 0, xe = (x0 + w > W) ? W - x0 : w;
        if (py < 0 || py >= H) continue;
        for (i = xs; i < xe; i++) {
            int ci = x0 + i - cx, cj = py - cy;
            u32 c = BACK[py * W + x0 + i];
            if (ci >= 0 && ci < CUR_W && cj >= 0 && cj < CUR_H) {
                u32 a = cur_a[cj * CUR_W + ci];
                if (a) { u32 g = cur_g[cj * CUR_W + ci]; c = mix(c, g * 0x010101u, a > 256 ? 256 : a); }
            }
            cbuf[j * w + i] = c;
        }
        if (xe > xs) put_row(py, x0 + xs, cbuf + j * w + xs, xe - xs);
    }
}
static void cursor_draw(void) {                     /* (re)draw cursor at current mouse position (tip = mx,my) */
    cur_blit(mx - 1, my - 1, CUR_W, CUR_H, mx - 1, my - 1);
    cur_x = mx; cur_y = my; cur_on = 1;
}
static void cursor_resize(void) {                   /* change the pointer size on the fly */
    cur_blit(cur_x - 1, cur_y - 1, CUR_W, CUR_H, -1000, -1000);    /* erase the old pointer */
    cursor_build();
    cursor_draw();
}
static void cursor_update(void) {                   /* call after the mouse moved */
    int dx = mx - cur_x, dy = my - cur_y;
    if (!cur_on) { cursor_draw(); return; }
    if (!dx && !dy) return;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    if (dx < CUR_W && dy < CUR_H) {                 /* close: one combined redraw, no flicker */
        int x0 = (cur_x < mx ? cur_x : mx) - 1, y0 = (cur_y < my ? cur_y : my) - 1;
        cur_blit(x0, y0, CUR_W + dx, CUR_H + dy, mx - 1, my - 1);
        cur_x = mx; cur_y = my;
    } else {                                        /* far: erase old, draw new */
        cur_blit(cur_x - 1, cur_y - 1, CUR_W, CUR_H, -1000, -1000);
        cursor_draw();
    }
}

/* ======================================================================
 *  wallpaper (generated - orange dunes + warm sky, like the concept art)
 * ====================================================================== */
static s16 ycurve[5][2048];
static void build_wall_part(int y0, int y1) {
    static const s16 LB[5] = { 590, 650, 730, 820, 910 };     /* base y   (1/1000 H) */
    static const s16 LA[5] = {  45,  55,  60,  55,  40 };     /* amplitude           */
    static const s16 LF[5] = { 922, 1280, 768, 1434, 1126 };  /* cycles*1024 / width */
    static const s16 LP[5] = { 100, 400, 700, 200, 900 };     /* phase               */
    static const s16 LT[5] = { -60, -40, 20, 60, 30 };        /* tilt                */
    static const u32 LC1[5] = { 0xF5CDA7, 0xF0AA72, 0xE48A4B, 0xC96A33, 0xA04C24 };
    static const u32 LC2[5] = { 0xEBB383, 0xDE8546, 0xC8692F, 0xA64F22, 0x7A3A1A };
    int x, y, i;
    int sx = W * 54 / 100, sy = H * 57 / 100, R = H * 40 / 100, core = H * 35 / 1000;
    s32 R2 = R * R, core2 = core * core, span = H * 22 / 100;
    if (y0 == 0)
    for (i = 0; i < 5; i++)
        for (x = 0; x < W; x++) {
            s32 ang = LP[i] + (x * LF[i]) / W;
            ycurve[i][x] = (s16)(H * LB[i] / 1000 + (H * LA[i] / 1000) * isin(ang) / 1024
                                 + (H * LT[i] / 1000) * (x - W / 2) / W);
        }
    for (y = y0; y < y1; y++) {
        u32 *row = WALL_D + y * W, skyc;
        s32 t = y * 256 / (H * 62 / 100);
        if (t > 256) t = 256;
        skyc = (t < 128) ? mix(0x3F8E9B, 0x8CC4C2, (u32)t * 2) : mix(0x8CC4C2, 0xF2DDB6, (u32)(t - 128) * 2);
        for (x = 0; x < W; x++) {
            int li = -1; u32 c; s32 dx = x - sx, dy = y - sy, d2 = dx * dx + dy * dy;
            for (i = 4; i >= 0; i--) if (y >= ycurve[i][x]) { li = i; break; }
            if (li < 0) c = skyc;
            else {
                s32 d = y - ycurve[li][x], tt = d * 256 / span;
                s32 st = isin(d * 1024 / 16) * 7 / 1024;     /* contour stripes */
                if (tt > 256) tt = 256;
                c = mix(LC1[li], LC2[li], (u32)tt);
                if (d < 2) c = mix(c, 0xFFE9C8, 60);
                else {
                    s32 r = (s32)((c >> 16) & 255) + st, g = (s32)((c >> 8) & 255) + st, b = (s32)(c & 255) + st;
                    if (r < 0) r = 0; if (r > 255) r = 255; if (g < 0) g = 0; if (g > 255) g = 255;
                    if (b < 0) b = 0; if (b > 255) b = 255;
                    c = ((u32)r << 16) | ((u32)g << 8) | (u32)b;
                }
            }
            if (d2 < R2) {
                u32 g = (u32)((R2 - d2) * 256 / R2), g2 = (g * g) >> 8;
                c = mix(c, 0xFFE9B8, (li < 0) ? g2 * 190 / 256 : g2 * 45 / 256);
                if (li < 0 && d2 < core2) c = mix(c, 0xFFF6DC, 200);
            }
            row[x] = c;
        }
    }
}

/* ======================================================================
 *  night-city wallpaper (generated - dark blurred skyline, cyan light bar,
 *  reflective floor - like the Nexora concept image)
 * ====================================================================== */
static u32 hash32(u32 x) { x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16; return x; }
static u32 dimc(u32 c, u32 f) { return ((((c & 0xFF00FF) * f) >> 8) & 0xFF00FF) | ((((c & 0x00FF00) * f) >> 8) & 0x00FF00); }
static s16 nbt[2][2048];
static int n_hz;
static void night_prep(void) {
    int l, x;
    n_hz = H * 66 / 100;
    for (l = 0; l < 2; l++) {
        int xs = 0; u32 seed = (u32)l * 977u + 13u;
        while (xs < W) {
            u32 hh = hash32(seed++ * 2654435u);
            int bw = W / 22 + (int)(hh % (u32)(W / 12));
            int ht = (l ? 20 : 12) + (int)((hh >> 8) % 32u);
            int top = n_hz - H * ht / 100;
            if (l == 1 && ((hh >> 20) % 10u) < 3u) top = n_hz;            /* gap in the near row */
            for (x = xs; x < xs + bw && x < W; x++) nbt[l][x] = (s16)top;
            xs += bw;
        }
    }
}
static u32 scene_px(int x, int y) {
    u32 c, t; int l;
    if (y < 0) y = 0;
    if (y >= n_hz) y = n_hz - 1;
    t = (u32)y * 256u / (u32)n_hz;
    c = mix(0x0A1118, 0x26394A, t);
    if (t > 150) c = mix(c, 0x3A5560, (t - 150) * 3 / 4);
    for (l = 0; l < 2; l++) {
        if (y >= nbt[l][x]) {
            u32 col = l ? 0x0B151B : 0x1A2C37, a = (u32)(y - nbt[l][x]) * 40u;
            u32 hv = hash32((u32)((x / 12) * 7919 + (y / 16) * 104729 + l * 31));
            if (a > 256) a = 256;
            if ((hv & 63) < 4 && (x % 12) < 5 && (y % 16) < 7)
                col = mix(col, (hv & 64) ? 0x6FD6D0 : 0xE8D9A8, l ? 70 : 45);   /* lit windows */
            c = mix(c, col, a);
        }
    }
    {   /* vertical cyan light bar */
        int cx = W * 815 / 1000, hw = W / 100, d = x - cx, g = W / 24;
        if (d < 0) d = -d;
        if (d < hw) c = mix(c, 0x3CF2E8, 235);
        else if (d < hw + g) { u32 f = (u32)(hw + g - d) * 256u / (u32)g; f = (f * f) >> 8; c = mix(c, 0x1FC4BC, f * 120 / 256); }
    }
    return c;
}
static void build_wall_night_part(u32 *dst, int y0, int y1) {
    int x, y;
    if (y0 == 0) night_prep();
    for (y = y0; y < y1; y++) {
        u32 *row = dst + y * W;
        for (x = 0; x < W; x++) {
            u32 c, vf; int ax_ = x - W / 2;
            if (y < n_hz) c = scene_px(x, y);
            else {
                int d = y - n_hz; u32 f = (u32)d * 256u / (u32)(H - n_hz), ra = 100 - f * 85 / 256;
                c = mix(0x0B1116, 0x020305, f);
                c = mix(c, scene_px(x, n_hz - 1 - d * 2), ra);                   /* reflection */
                if (d == 10 || d == 34 || d == 80 || d == 150) c = mix(c, 0x4A6772, 26);   /* gloss lines */
                {   /* cyan light streak on the right side of the floor */
                    int ys = H * 755 / 1000, dy = y - ys, xs = W * 86 / 100;
                    if (dy < 0) dy = -dy;
                    if (dy < 14 && x > xs) {
                        u32 g = (u32)(14 - dy) * 256u / 14u, a = (u32)(x - xs) * 256u / (u32)(W - xs);
                        g = (g * g) >> 8;
                        c = mix(c, 0x35E8DC, (g * a >> 8) * 210 / 256);
                    }
                }
            }
            if (ax_ < 0) ax_ = -ax_;
            vf = 256 - (u32)ax_ * 80u / (u32)(W / 2);
            if (y < H / 8) vf = vf * (190u + (u32)y * 66u / (u32)(H / 8)) >> 8;
            row[x] = dimc(c, vf);
        }
    }
}

/* ======================================================================
 *  photo wallpapers: read from the disk image (walls.bin at sector 4096)
 * ====================================================================== */
static int bw_dune, bw_night, bw_disk, bw_need;      /* lazy wallpaper build: rows done; bw_need 0 night, 1 desert, 2 none (photo) */
#define WP_LBA 4096
#define WP_W 800
#define WP_H 450
#define TW_ 128
#define TH_ 72
static const char *WPN[9] = { "Night City", "Desert", "Glass Spheres", "Blue Curves", "Twin Orbs", "Silk", "Fuji Autumn", "Sunset Cat", "Fantasy Falls" };
static void thumb_from(u32 *dst, const u32 *src) {
    int x, y;
    for (y = 0; y < TH_; y++) for (x = 0; x < TW_; x++) dst[y * TW_ + x] = src[(y * H / TH_ + H / (2 * TH_)) * W + x * W / TW_ + W / (2 * TW_)];
}
static void dune_step(int n) {                      /* build n more rows of the desert wallpaper */
    if (bw_dune >= H) return;
    if (n > H - bw_dune) n = H - bw_dune;
    build_wall_part(bw_dune, bw_dune + n); bw_dune += n;
    if (bw_dune >= H) thumb_from(THUMBS + TW_ * TH_, WALL_D);
}
static void night_step(int n) {                     /* same for the night-city wallpaper */
    if (bw_night >= H) return;
    if (n > H - bw_night) n = H - bw_night;
    build_wall_night_part(WALL_N, bw_night, bw_night + n); bw_night += n;
    if (bw_night >= H) thumb_from(THUMBS, WALL_N);
}
static void dune_finish(void)  { while (bw_dune < H)  dune_step(64); }
static void night_finish(void) { while (bw_night < H) night_step(64); }
static void idle_build(int n) {                     /* spare time: build the wallpaper that is not needed yet */
    if (bw_disk < 2) return;
    if (bw_night < H) night_step(n); else if (bw_dune < H) dune_step(n);
}
static const char *wp_name(int i) { return (i >= 2 && wp_ver == 2) ? wpn[i - 2] : WPN[i]; }
static void wp_init(void) {                         /* find the wallpaper pack and load the previews */
    u8 *raw = (u8 *)TMP; int i, k, j;
    disk_mb = ata_identify_mb();
    nwp = 0;
    if (ata_read(WP_LBA, 1, raw) == 0 && raw[0] == 'N' && raw[1] == 'X' && raw[2] == 'W' && raw[3] == 'P') {
        nwp = raw[4]; if (nwp > 8) nwp = 8;
        wp_ver = (raw[5] == 2) ? 2 : 1; wpw = wp_ver == 2 ? 1920 : 800; wph = wp_ver == 2 ? 1080 : 450;
        if (wp_ver == 1 && nwp > 7) nwp = 7;
        for (i = 0; i < 8; i++) {                    /* names written by make_walls.py */
            for (j = 0; j < 19 && raw[16 + i * 20 + j] >= 32 && raw[16 + i * 20 + j] < 127; j++) wpn[i][j] = (char)raw[16 + i * 20 + j];
            wpn[i][j] = 0;
            if (!j) { wpn[i][0] = 'W'; wpn[i][1] = 'a'; wpn[i][2] = 'l'; wpn[i][3] = 'l'; wpn[i][4] = (char)('1' + i); wpn[i][5] = 0; }
        }
        for (i = 0; i < nwp; i++) {
            if (ata_read(WP_LBA + 1 + (u32)i * 64, 54, raw)) { nwp = i; break; }
            for (k = 0; k < TW_ * TH_; k++) THUMBS[(2 + i) * TW_ * TH_ + k] = ((u32)raw[k * 3] << 16) | ((u32)raw[k * 3 + 1] << 8) | raw[k * 3 + 2];
        }
    }
}
static void wp_load_photo(int p) {                  /* disk -> screen size (v2 packs are already 1920x1080 = no blur) */
    static int xi[2048]; static u8 xf[2048];
    u8 *raw = (u8 *)TMP; int x, y, yi_;
    u32 secs = wp_ver == 2 ? 12150u : 2110u, stride = wp_ver == 2 ? 12150u : 2112u;
    u32 sx = (wpw << 16) / (u32)W, sy = (wph << 16) / (u32)H;
    if (ata_read(WP_LBA + 1 + 8 * 64 + (u32)p * stride, secs, raw)) return;
    if (wpw == (u32)W && wph == (u32)H) {            /* exact size: straight copy */
        for (y = 0; y < H; y++) { const u8 *r = raw + (u32)y * wpw * 3; u32 *row = WALL_P + (u32)y * (u32)W; for (x = 0; x < W; x++) row[x] = ((u32)r[x * 3] << 16) | ((u32)r[x * 3 + 1] << 8) | r[x * 3 + 2]; }
        return;
    }
    for (x = 0; x < W; x++) {
        u32 u = (u32)x * sx + (sx >> 1); u = u >= 0x8000 ? u - 0x8000 : 0;
        xi[x] = (int)(u >> 16); xf[x] = (u8)((u >> 8) & 255);
        if (xi[x] > (int)wpw - 2) { xi[x] = (int)wpw - 2; xf[x] = 255; }
    }
    for (y = 0; y < H; y++) {
        u32 v = (u32)y * sy + (sy >> 1), fy; const u8 *r0, *r1; u32 *row = WALL_P + (u32)y * (u32)W;
        v = v >= 0x8000 ? v - 0x8000 : 0; yi_ = (int)(v >> 16); fy = (v >> 8) & 255;
        if (yi_ > (int)wph - 2) { yi_ = (int)wph - 2; fy = 255; }
        r0 = raw + (u32)yi_ * wpw * 3; r1 = r0 + wpw * 3;
        for (x = 0; x < W; x++) {
            int i0 = xi[x] * 3; u32 fx = xf[x], c, out = 0;
            for (c = 0; c < 3; c++) {
                u32 top = r0[i0 + c] * (256 - fx) + r0[i0 + 3 + c] * fx, bot = r1[i0 + c] * (256 - fx) + r1[i0 + 3 + c] * fx;
                out = (out << 8) | ((top * (256 - fy) + bot * fy) >> 16);
            }
            row[x] = out;
        }
    }
}
static u32 *wp_wall(void) { return wp_choice >= 2 ? WALL_P : (wp_choice ? WALL_D : WALL_N); }
static void wp_select(int i) {
    if (i == 0) night_finish(); else if (i == 1) dune_finish();
    if (i >= 2) { if (i - 2 >= nwp) return; wp_load_photo(i - 2); }
    wp_choice = i; WALL = wp_wall();
}

/* ======================================================================
 *  RTC clock
 * ====================================================================== */
struct tm_ { int h, m, s, day, mon, year; };
static const char *MONTHS[] = { "January","February","March","April","May","June","July",
                                "August","September","October","November","December" };
static const char *DAYS[]   = { "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday" };

static int dim(int y, int m) {
    static const u8 d[] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    return (m == 2 && ((y % 4 == 0 && y % 100) || y % 400 == 0)) ? 29 : d[m - 1];
}
static int dow(int y, int m, int d) {
    static const int t[] = { 0,3,2,5,0,3,5,1,4,6,2,4 };
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}
#ifndef HOST
static u8 cmos(u8 r) { outb(0x70, r); return inb(0x71); }
#endif
static void rtc_time(struct tm_ *t) {
    u8 s, m, h, d, mo, y;
#ifdef HOST
    host_rtc(&s, &m, &h, &d, &mo, &y);
#else
    u8 b, s2, m2, h2; int guard = 100000;
    do {
        while ((cmos(0x0A) & 0x80) && --guard) { }
        s = cmos(0); m = cmos(2); h = cmos(4); d = cmos(7); mo = cmos(8); y = cmos(9);
        s2 = cmos(0); m2 = cmos(2); h2 = cmos(4);
    } while ((s != s2 || m != m2 || h != h2) && --guard);
    b = cmos(0x0B);
    if (!(b & 4)) {                                       /* BCD -> binary */
        u8 pm = h & 0x80;
        s = (u8)((s & 15) + (s >> 4) * 10); m = (u8)((m & 15) + (m >> 4) * 10);
        h = (u8)(((h & 0x7F) & 15) + ((h & 0x7F) >> 4) * 10); d = (u8)((d & 15) + (d >> 4) * 10);
        mo = (u8)((mo & 15) + (mo >> 4) * 10); y = (u8)((y & 15) + (y >> 4) * 10);
        if (!(b & 2) && pm) h = (u8)((h % 12) + 12);
    } else if (!(b & 2) && (h & 0x80)) h = (u8)(((h & 0x7F) % 12) + 12);
#endif
    t->s = s; t->year = 2000 + y; t->mon = mo ? mo : 1; t->day = d ? d : 1;
    int mins = h * 60 + m + TZS[tz_idx].m;
    while (mins < 0)     { mins += 1440; if (--t->day < 1) { if (--t->mon < 1) { t->mon = 12; t->year--; } t->day = dim(t->year, t->mon); } }
    while (mins >= 1440) { mins -= 1440; if (++t->day > dim(t->year, t->mon)) { t->day = 1; if (++t->mon > 12) { t->mon = 1; t->year++; } } }
    t->h = mins / 60; t->m = mins % 60;
}

/* ======================================================================
 *  UI pieces
 * ====================================================================== */
static void glass(int x, int y, int w, int h, int r) {
    rrect(x, y, w, h, r, 0xFFFFFF, gl_edge);
    rrect(x + 1, y + 1, w - 2, h - 2, r - 1, 0x0B1018, gl_fill);
}
static void time_str(const struct tm_ *t, char *out, char *ampm) {
    int h12 = t->h % 12 ? t->h % 12 : 12;
    if (clock24) { char mm[4]; out[0] = 0; u2s(out, (u32)t->h, 2); scat(out, ":"); u2s(mm, (u32)t->m, 2); scat(out, mm); ampm[0] = 0; return; }
    out[0] = 0; u2s(out, (u32)h12, 1); scat(out, ":");
    { char mm[4]; u2s(mm, (u32)t->m, 2); scat(out, mm); }
    ampm[0] = t->h >= 12 ? 'P' : 'A'; ampm[1] = 'M'; ampm[2] = 0;
}
static void date_str(const struct tm_ *t, char *out) {
    out[0] = 0; scat(out, DAYS[dow(t->year, t->mon, t->day)]); scat(out, ", ");
    { char n[6]; u2s(n, (u32)t->day, 1); scat(out, n); }
    scat(out, " "); scat(out, MONTHS[t->mon - 1]);
}
#define CLK_PW 500
#define CLK_PH 270
static void clock_rect(int *x, int *y, int *w, int *h) { *x = W - CLK_PW - 56 - 4; *y = 52; *w = CLK_PW + 8; *h = CLK_PH + 8; }
static void clock_panel(void) {
    struct tm_ t; char ts[12], ap[4], ds[40];
    int x = W - CLK_PW - 56, y = 56, base = y + 128, ex;
    rtc_time(&t); time_str(&t, ts, ap); date_str(&t, ds);
    glass(x, y, CLK_PW, CLK_PH, 30);
    ex = draw_text(F_CLOCK, x + 36, base, ts, 0xFFFFFF, 256);
    draw_text(F_BIG, ex + 14, base, ap, 0xFFFFFF, 215);
    draw_text(F_BIG, x + 38, base + 56, ds, 0xFFFFFF, 240);
    draw_text(F_UI, x + 40, base + 100,
              t.h < 12 ? "Good morning" : t.h < 18 ? "Good afternoon" : "Good evening", 0xFFFFFF, 170);
}
static void redraw_clock(void) {
    int x, y, w, h; clock_rect(&x, &y, &w, &h);
    restore(x, y, w, h); clock_panel(); present(x, y, w, h);
}
static void corner_brand(int x, int y) {
    draw_logo(x, y, 42, 49, 256);
    text_sh(F_BIG, x + 56, y + 36, "Nexora OS", 0xFFFFFF, 240);
}

/* ---- keyboard ---- */
static const char SC_NORM[] = "\0\033" "1234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
static int  kb_shift, kb_ext, kb_ctrl;
static int shift_sym(int c) {
    switch (c) {
    case '1': return '!'; case '2': return '@'; case '3': return '#'; case '4': return '$'; case '5': return '%';
    case '6': return '^'; case '7': return '&'; case '8': return '*'; case '9': return '('; case '0': return ')';
    case '-': return '_'; case '=': return '+'; case '[': return '{'; case ']': return '}'; case ';': return ':';
    case '\'': return '"'; case ',': return '<'; case '.': return '>'; case '/': return '?'; case '\\': return '|'; case '`': return '~';
    }
    return c;
}
/* returns an ASCII char, or 0 for nothing, 10 = Enter, 8 = Backspace, 27 = Esc */
static int key_char(void) {
    int sc = plat_key();
    if (sc < 0) return 0;
    if (sc == 0xE0) { kb_ext = 1; return 0; }
    if (sc == 0x2A || sc == 0x36) { kb_shift = 1; return 0; }
    if (sc == 0xAA || sc == 0xB6) { kb_shift = 0; return 0; }
    if (sc == 0x1D) { kb_ctrl = 1; kb_ext = 0; return 0; }
    if (sc == 0x9D) { kb_ctrl = 0; kb_ext = 0; return 0; }
    if (sc & 0x80) { kb_ext = 0; return 0; }
    {
        int ext = kb_ext; kb_ext = 0;
        if (ext) {
            switch (sc) {
                case 0x48: return 0x110; case 0x50: return 0x111; case 0x49: return 0x112; case 0x51: return 0x113; case 0x53: return 0x114; case 0x4B: return 0x116; case 0x4D: return 0x117;
            }
            return 0;
        }
        if (!ext) {
            switch (sc) {
                case 0x3C: return 0x115;               /* F2 = rename */
                case 0x47: return '7'; case 0x48: return '8'; case 0x49: return '9';
                case 0x4B: return '4'; case 0x4C: return '5'; case 0x4D: return '6';
                case 0x4F: return '1'; case 0x50: return '2'; case 0x51: return '3';
                case 0x52: return '0';
                case 0x3D: return 0x103;               /* F3 = performance overlay */
            }
        }
        if (sc < (int)sizeof(SC_NORM) - 1) {
            int c = SC_NORM[sc];
            if (kb_ctrl && c >= 'a' && c <= 'z') return 0x200 + (c - 'a');
            if (kb_shift && c >= 'a' && c <= 'z') c -= 32; else if (kb_shift) c = shift_sym(c);
            return c;
        }
    }
    return 0;
}

/* ======================================================================
 *  SCENE 1 : boot (teal, logo fade, loading bar)
 * ====================================================================== */
static void splash_bg_rect(int x, int y, int w, int h) {
    int j;
    for (j = y; j < y + h; j++) {
        if ((unsigned)j >= (unsigned)H) continue;
        fill_rect(x, j, w, 1, mix(0x1B1D23, 0x0D0E12, (u32)(j * 256 / H)), 256);
    }
}
/* ---- settings are saved on the disk (sector 2800) so they survive a restart ---- */
#define ST_LBA 2800
static int st_dirty;
static void settings_save(void) {
    static u8 sb[512], chk[512]; int i;
    for (i = 0; i < 512; i++) sb[i] = 0;
    sb[0] = 'N'; sb[1] = 'X'; sb[2] = 'S'; sb[3] = 'T';
    sb[4] = (u8)wp_choice; sb[5] = (u8)mspeed; sb[6] = (u8)glass_lvl; sb[7] = (u8)show_w; sb[8] = (u8)clock24; sb[9] = (u8)cur_level;
    sb[10] = (u8)accent; sb[11] = (u8)anim_lvl; sb[12] = (u8)accel_on; sb[13] = (u8)show_names; sb[14] = (u8)autolock_lvl;
    for (i = 0; i < 23 && uname[i]; i++) sb[16 + i] = (u8)uname[i];
    for (i = 0; i < 23 && upass[i]; i++) sb[40 + i] = (u8)upass[i];
    sb[64] = (u8)tz_idx; sb[65] = (u8)kb_rate; sb[66] = (u8)kb_delay; sb[67] = (u8)win_theme; sb[68] = (u8)win_glass; sb[69] = (u8)autooff_lvl; sb[71] = (u8)snake_hi; sb[72] = (u8)(snake_hi >> 8); sb[70] = 0x5A;     /* 0x5A = the new fields are valid (older saves do not have it) */
    save_state = -1;
    if (ata_write(ST_LBA, sb) == 0 && ata_read(ST_LBA, 1, chk) == 0) {          /* read it back to be sure it really was written */
        for (i = 0; i < 128 && chk[i] == sb[i]; i++) { }
        if (i == 128) save_state = 1;
    }
}
static void settings_load(void) {
    static u8 sb[512]; int i, n;
    if (ata_read(ST_LBA, 1, sb) != 0 || sb[0] != 'N' || sb[1] != 'X' || sb[2] != 'S' || sb[3] != 'T') return;
    if (sb[5] <= 4) mspeed = sb[5];
    if (sb[6] <= 4) glass_lvl = sb[6];
    show_w = sb[7] ? 1 : 0; clock24 = sb[8] ? 1 : 0;
    if (sb[9] <= 4) cur_level = sb[9];
    if (sb[10] <= 5) accent = sb[10];
    if (sb[11] <= 3) anim_lvl = sb[11];
    accel_on = sb[12] ? 1 : 0;
    show_names = sb[13] ? 1 : 0; if (sb[14] <= 4) autolock_lvl = sb[14];
    for (n = 0; n < 23 && sb[16 + n] >= 32 && sb[16 + n] < 127; n++) { }
    if (n > 0) { for (i = 0; i < n; i++) uname[i] = (char)sb[16 + i]; uname[n] = 0; }
    for (n = 0; n < 23 && sb[40 + n] >= 32 && sb[40 + n] < 127; n++) { }
    if (n >= 4) { for (i = 0; i < n; i++) upass[i] = (char)sb[40 + i]; upass[n] = 0; }
    if (sb[70] == 0x5A) {
        snake_hi = sb[71] | (sb[72] << 8);
        if (sb[64] < 16) tz_idx = sb[64];
        if (sb[65] <= 3) kb_rate = sb[65];
        if (sb[66] <= 2) kb_delay = sb[66];
        if (sb[67] <= 3) win_theme = sb[67];
        win_glass = sb[68] ? 1 : 0;
        if (sb[69] <= 4) autooff_lvl = sb[69];
    }
    kbd_apply();
    save_state = 1;
    if (sb[4] == 1) { wp_choice = 1; WALL = WALL_D; bw_need = 1; }
    else if (sb[4] >= 2 && sb[4] - 2 < nwp) { wp_load_photo(sb[4] - 2); wp_choice = sb[4]; WALL = WALL_P; bw_need = 2; }
}

/* ---- start-up work, done in small slices while the logo / loading bar is on screen ---- */
static int fs_tried;
static void fs_init(void);
static int boot_work(u32 budget_ms) {                /* returns 1 when everything is ready */
    u32 t0 = ms_now();
    do {
        if (bw_disk == 0)      { wp_init(); bw_disk = 1; }
        else if (bw_disk == 2 && !fs_tried) { fs_tried = 1; fs_init(); }
        else if (bw_disk == 1) { settings_load(); bw_disk = 2; }                 /* also decides which wallpaper is needed now */
        else if (bw_need == 0 && bw_night < H) night_step(8);
        else if (bw_need == 1 && bw_dune < H)  dune_step(8);
        else return 1;
    } while (ms_now() - t0 < budget_ms);
    return bw_disk >= 2 && (bw_need == 2 || (bw_need == 0 && bw_night >= H) || (bw_need == 1 && bw_dune >= H));
}
static u32 boot_progress(void) {                     /* 0..1000 */
    if (bw_disk < 2) return bw_disk ? 50u : 0u;
    if (bw_need == 2) return 1000u;
    return 100u + (u32)(bw_need ? bw_dune : bw_night) * 900u / (u32)H;
}
static void boot_sequence(void) {
    int dh = H * 46 / 100, dw, top, bar_w, bar_x, bar_y, lx, ly;
    u32 t0, e;
    if (dh > 467) dh = 467;
    dw = 400 * dh / 467;
    top = (H - (dh + 170)) / 2; if (top < 10) top = 10;
    lx = (W - dw) / 2; ly = top;
    bar_w = 480; if (bar_w > W - 100) bar_w = W - 100;
    bar_x = (W - bar_w) / 2; bar_y = top + dh + 56;

    /* 1) aqua-dark screen for half a second (the wallpapers already start building) */
    cv = BACK; fill_rect(0, 0, W, H, TEAL_COLOR, 256); present(0, 0, W, H);
    t0 = ms_now(); SNAP("01_teal");
    while (ms_now() - t0 < 150) { if (boot_work(8)) plat_wait(8); }

    /* 2) blank, then the dark splash background opens */
    memcpy(SCR, BACK, (unsigned)W * H * 4);
    splash_bg_rect(0, 0, W, H);
    SNAP("02_before_fade");
    crossfade_dip(260);

    /* 3) logo fades in */
    t0 = ms_now();
    while ((e = ms_now() - t0) < 300) {
        u32 f0 = ms_now(), a = e * 256 / 300;
        a = (a * a) >> 8;                                    /* ease-in */
        boot_work(10);
        splash_bg_rect(lx - 4, ly - 4, dw + 8, dh + 8);
        draw_logo(lx, ly, dw, dh, a);
        present(lx - 4, ly - 4, dw + 8, dh + 8);
        if (e > 300) SNAP("03_logo_fade");
        frame_wait(f0, 16);
    }
    splash_bg_rect(lx - 4, ly - 4, dw + 8, dh + 8);
    draw_logo(lx, ly, dw, dh, 256); present(lx - 4, ly - 4, dw + 8, dh + 8);

    /* 4) loading bar: follows the real work, at least 1.2 s so it is smooth */
    t0 = ms_now();
    for (;;) {
        u32 f0 = ms_now(), p, pt, pw;
        char pct[8];
        boot_work(14);
        e = f0 - t0; if (e > 500) e = 500;
        pt = e * 1000 / 500; pw = boot_progress();
        p = pt < pw ? pt : pw;
        splash_bg_rect(bar_x - 10, bar_y - 20, bar_w + 20, 120);
        rrect(bar_x, bar_y, bar_w, 8, 4, 0x2B2F38, 256);
        if (p > 0) {
            int fw = (int)((u32)bar_w * p / 1000);
            if (fw < 8) fw = 8;
            rrect(bar_x, bar_y, fw, 8, 4, 0x4C8DFF, 256);
            rrect(bar_x, bar_y, fw, 4, 2, 0xFFFFFF, 46);
        }
        u2s(pct, p / 10, 1); scat(pct, "%");
        text_c(F_BIG, W / 2, bar_y + 58, pct, 0xFFFFFF, 235);
        text_c(F_UI, W / 2, bar_y + 92,
               p < 250 ? "Initializing kernel..." : p < 500 ? "Loading drivers..." :
               p < 750 ? "Preparing display..." : "Starting Nexora OS...", 0xB8BCC8, 230);
        present(bar_x - 10, bar_y - 20, bar_w + 20, 120);
        if (p >= 500) SNAP("04_progress");
        if (p >= 1000) break;
        frame_wait(f0, 16);
    }
    plat_wait(30);
}

/* ======================================================================
 *  NEW UI : small helpers
 * ====================================================================== */
static u32 ui_acc = 0x2FD8D0;      /* accent colour (cyan on desktop, blue on lock screen) */
static int ui_dark = 1;            /* 1 = dark cyan glass (desktop), 0 = light glass (lock) */

static void panel(int x, int y, int w, int h, int r) {
    if (ui_dark) { rrect(x, y, w, h, r, ACC2[accent], 64); rrect(x + 1, y + 1, w - 2, h - 2, r - 1, 0x08161C, GLA[glass_lvl]); }
    else glass(x, y, w, h, r);
}
static void line(int x0, int y0, int x1, int y1, int t, u32 col, u32 a) {
    int dx = x1 - x0, dy = y1 - y0, adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy, n = adx > ady ? adx : ady, i;
    if (!n) n = 1;
    for (i = 0; i <= n; i++) fill_rect(x0 + dx * i / n - t / 2, y0 + dy * i / n - t / 2, t, t, col, a);
}
static void diamond(int cx, int cy, int r, u32 col, u32 a) {            /* password symbol */
    int x, y;
    for (y = -r - 1; y <= r + 1; y++)
        for (x = -r - 1; x <= r + 1; x++) {
            int dx2 = 2 * x + 1, dy2 = 2 * y + 1, d2, t; u32 cov;
            if (dx2 < 0) dx2 = -dx2;
            if (dy2 < 0) dy2 = -dy2;
            d2 = dx2 + dy2; t = 2 * r - d2;
            if (t < -2) continue;
            cov = (t >= 2) ? 256u : (u32)(128 + t * 64);
            px_blend(cx + x, cy + y, col, (a * cov) >> 8);
        }
}
static int text_r(const u8 *f, int rx, int yb, const char *s, u32 col, u32 a) { return draw_text(f, rx - text_w(f, s), yb, s, col, a); }
static int lc(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

/* ---- NXFS memory + clock (the file system lives on the data disk) ---- */
#ifdef HOST
static u8 fs_ram_h[0x200000];
#define FS_PTR(o) (fs_ram_h + (o))
#else
#define FS_PTR(o) ((u8 *)(0x07000000u + (o)))
#endif
static u32 fs_time(void);
static void fs_mem(void);
/* ======================================================================
 *  NXFS  -  the Nexora file system
 *  Lives on a second (data) disk, so rebuilding the OS never touches your files.
 *  4 KB blocks.  Block 0 = super block, then the bitmap, then 2048 inodes (64 bytes each), then data.
 *  A file = 12 direct blocks + 1 indirect block (up to 4.2 MB).  A folder = a file that holds 32 byte entries.
 *  Needs from the platform:  fs_hw_sectors()  fs_hw_rd()  fs_hw_wr()  fs_time()  and the buffers set up in fs_mem().
 * ====================================================================== */
#define FS_BS      4096u
#define FS_SPB     8u
#define FS_NINO    2048u
#define FS_MAXBLK  65536u                  /* manages at most 256 MB */
#define FS_ROOT    1u
#define FS_NAMEMAX 27
#define FS_FILE    1
#define FS_DIR     2
#define FS_OK       0
#define FS_EIO     -1
#define FS_EEXIST  -2
#define FS_ENOSPC  -3
#define FS_ENAME   -4
#define FS_ENOENT  -5
#define FS_ENOINO  -6
struct fs_ino_  { u16 type, links; u32 size, mtime, d[12], ind; };          /* 64 bytes */
struct fs_dent_ { u32 ino; char name[28]; };                                /* 32 bytes */
struct fs_ent_  { u32 ino, size, mtime; u16 type; char name[28]; };
struct fs_sb_   { u32 magic, version, nblk, bm_blk, bm_n, ino_blk, ino_n, data_blk, free_blk; };
static struct fs_sb_ fs_sb;
static int fs_state;                       /* 0 = no data disk, 1 = ready, -1 = a disk that is not ours (left alone) */
static u8 *fs_bm, *fs_b1, *fs_b2, *fs_b3, *fs_bi, *fs_z;                   /* bitmap + scratch blocks */
static struct fs_ino_ *fs_in;                                                /* whole inode table lives in RAM */
static u32 fs_hint, fs_ihint, fs_bi_blk;
static int fs_dbm[2], fs_dsb;

static int fs_rdb(u32 b, void *p)       { return fs_hw_rd(b * FS_SPB, FS_SPB, p); }
static int fs_wrb(u32 b, const void *p) { return fs_hw_wr(b * FS_SPB, FS_SPB, p); }
static void fs_put_ino(u32 ino) { fs_wrb(fs_sb.ino_blk + ino / 64u, (u8 *)fs_in + (ino / 64u) * FS_BS); }
static void fs_commit(void) {              /* write what changed: bitmap blocks and the super block */
    int i;
    for (i = 0; i < 2; i++) if (fs_dbm[i]) { fs_wrb(fs_sb.bm_blk + (u32)i, fs_bm + (u32)i * FS_BS); fs_dbm[i] = 0; }
    if (fs_dsb) { memset(fs_b3, 0, FS_BS); memcpy(fs_b3, &fs_sb, sizeof fs_sb); fs_wrb(0, fs_b3); fs_dsb = 0; }
}
static u32 fs_alloc(void) {
    u32 i, n = fs_sb.nblk, b;
    for (i = 0; i < n; i++) {
        b = fs_hint + i; if (b >= n) b -= n;
        if (b >= fs_sb.data_blk && !(fs_bm[b >> 3] & (1u << (b & 7)))) {
            fs_bm[b >> 3] |= (u8)(1u << (b & 7)); fs_dbm[b >> 15] = 1; fs_sb.free_blk--; fs_dsb = 1; fs_hint = b + 1; return b;
        }
    }
    return 0;
}
static void fs_free(u32 b) {
    if (b < fs_sb.data_blk || b >= fs_sb.nblk) return;
    if (fs_bm[b >> 3] & (1u << (b & 7))) { fs_bm[b >> 3] &= (u8)~(1u << (b & 7)); fs_dbm[b >> 15] = 1; fs_sb.free_blk++; fs_dsb = 1; }
}
/* block number of block k of a file; alloc = 1 creates it. 0 = none / disk full */
static u32 fs_bmap(struct fs_ino_ *ip, u32 k, int alloc) {
    u32 b;
    if (k < 12) { b = ip->d[k]; if (!b && alloc) { b = fs_alloc(); ip->d[k] = b; } return b; }
    k -= 12; if (k >= 1024) return 0;
    if (!ip->ind) {
        if (!alloc) return 0;
        b = fs_alloc(); if (!b) return 0;
        fs_wrb(b, fs_z); ip->ind = b; fs_bi_blk = 0;
    }
    if (fs_bi_blk != ip->ind) { fs_rdb(ip->ind, fs_bi); fs_bi_blk = ip->ind; }
    b = ((u32 *)fs_bi)[k];
    if (!b && alloc) { b = fs_alloc(); if (!b) return 0; ((u32 *)fs_bi)[k] = b; fs_wrb(ip->ind, fs_bi); }
    return b;
}
static u32 fs_nblocks(struct fs_ino_ *ip) {
    u32 i, n = 0;
    for (i = 0; i < 12; i++) if (ip->d[i]) n++;
    if (ip->ind) { n++; fs_rdb(ip->ind, fs_bi); fs_bi_blk = ip->ind; for (i = 0; i < 1024; i++) if (((u32 *)fs_bi)[i]) n++; }
    return n;
}
static void fs_trunc(struct fs_ino_ *ip) {
    u32 i;
    for (i = 0; i < 12; i++) { if (ip->d[i]) fs_free(ip->d[i]); ip->d[i] = 0; }
    if (ip->ind) {
        fs_rdb(ip->ind, fs_bi);
        for (i = 0; i < 1024; i++) if (((u32 *)fs_bi)[i]) fs_free(((u32 *)fs_bi)[i]);
        fs_free(ip->ind); ip->ind = 0;
    }
    fs_bi_blk = 0; ip->size = 0;
}
static int fs_streq_ci(const char *a, const char *b) { while (*a && lc(*a) == lc(*b)) { a++; b++; } return lc(*a) == lc(*b); }
static int fs_name_ok(const char *n) {
    int i = 0;
    if (!n[0]) return 0;
    for (; n[i]; i++) { if (i >= FS_NAMEMAX) return 0; if ((unsigned char)n[i] < 32 || n[i] == '/' || n[i] == '\\' || n[i] == ':' || n[i] == '*' || n[i] == '?' || n[i] == '"' || n[i] == '<' || n[i] == '>' || n[i] == '|' || (unsigned char)n[i] > 126) return 0; }
    if (n[0] == ' ' || n[i - 1] == ' ') return 0;
    if (n[0] == '.' && (!n[1] || (n[1] == '.' && !n[2]))) return 0;
    return 1;
}

/* ---- folders ---- */
static u32 fs_lookup(u32 dir, const char *name, u32 *oblk, u32 *oidx) {
    struct fs_ino_ *ip; u32 nb, k, i, b; struct fs_dent_ *de;
    if (dir == 0 || dir >= FS_NINO) return 0;
    ip = &fs_in[dir]; if (ip->type != FS_DIR) return 0;
    nb = ip->size / FS_BS;
    for (k = 0; k < nb; k++) {
        b = fs_bmap(ip, k, 0); if (!b) continue;
        fs_rdb(b, fs_b1); de = (struct fs_dent_ *)fs_b1;
        for (i = 0; i < 128; i++) if (de[i].ino && fs_streq_ci(de[i].name, name)) { if (oblk) *oblk = b; if (oidx) *oidx = i; return de[i].ino; }
    }
    return 0;
}
static int fs_dir_add(u32 dir, const char *name, u32 ino) {
    struct fs_ino_ *ip = &fs_in[dir]; u32 nb = ip->size / FS_BS, k, i, b; struct fs_dent_ *de; int n;
    for (k = 0; k < nb; k++) {
        b = fs_bmap(ip, k, 0); if (!b) continue;
        fs_rdb(b, fs_b1); de = (struct fs_dent_ *)fs_b1;
        for (i = 0; i < 128; i++) if (!de[i].ino) {
            de[i].ino = ino; memset(de[i].name, 0, 28); for (n = 0; name[n] && n < 27; n++) de[i].name[n] = name[n];
            fs_wrb(b, fs_b1); return FS_OK;
        }
    }
    if (nb >= 12u + 1024u) return FS_ENOSPC;
    b = fs_bmap(ip, nb, 1); if (!b) return FS_ENOSPC;
    memset(fs_b1, 0, FS_BS); de = (struct fs_dent_ *)fs_b1;
    de[0].ino = ino; for (n = 0; name[n] && n < 27; n++) de[0].name[n] = name[n];
    fs_wrb(b, fs_b1); ip->size += FS_BS; fs_put_ino(dir);
    return FS_OK;
}
static void fs_dir_clear(u32 blk, u32 idx) { fs_rdb(blk, fs_b1); ((struct fs_dent_ *)fs_b1)[idx].ino = 0; fs_wrb(blk, fs_b1); }
static u32 fs_first_child(u32 dir, u32 *oblk, u32 *oidx) {
    struct fs_ino_ *ip = &fs_in[dir]; u32 nb = ip->size / FS_BS, k, i, b; struct fs_dent_ *de;
    for (k = 0; k < nb; k++) {
        b = fs_bmap(ip, k, 0); if (!b) continue;
        fs_rdb(b, fs_b1); de = (struct fs_dent_ *)fs_b1;
        for (i = 0; i < 128; i++) if (de[i].ino) { *oblk = b; *oidx = i; return de[i].ino; }
    }
    return 0;
}
/* create a file or folder inside `dir`. returns its inode number, or a negative error */
static int fs_create(u32 dir, const char *name, int type) {
    u32 i, ino = 0; int r;
    if (!fs_name_ok(name)) return FS_ENAME;
    if (fs_lookup(dir, name, 0, 0)) return FS_EEXIST;
    for (i = 0; i < FS_NINO; i++) { u32 c = 1 + (fs_ihint + i) % (FS_NINO - 1); if (fs_in[c].type == 0) { ino = c; break; } }
    if (!ino) return FS_ENOINO;
    if (fs_sb.free_blk < 3) return FS_ENOSPC;
    memset(&fs_in[ino], 0, sizeof fs_in[ino]);
    fs_in[ino].type = (u16)type; fs_in[ino].links = 1; fs_in[ino].mtime = fs_time();
    r = fs_dir_add(dir, name, ino);
    if (r < 0) { fs_in[ino].type = 0; return r; }
    fs_ihint = ino; fs_put_ino(ino); fs_commit();
    return (int)ino;
}
static void fs_rm_tree(u32 ino, int depth) {
    struct fs_ino_ *ip = &fs_in[ino];
    if (ip->type == FS_DIR && depth < 40) { u32 c, bl, ix; while ((c = fs_first_child(ino, &bl, &ix)) != 0) { fs_rm_tree(c, depth + 1); fs_dir_clear(bl, ix); } }
    fs_trunc(ip); ip->type = 0; ip->links = 0; fs_put_ino(ino);
}
static int fs_remove(u32 dir, const char *name) {          /* file, or folder with everything inside */
    u32 bl, ix, ino = fs_lookup(dir, name, &bl, &ix);
    if (!ino) return FS_ENOENT;
    if (ino == FS_ROOT) return FS_EIO;
    fs_rm_tree(ino, 0); fs_dir_clear(bl, ix); fs_commit();
    return FS_OK;
}
static int fs_rename(u32 dir, const char *from, const char *to) {
    u32 bl, ix, ino; int n;
    if (!fs_name_ok(to)) return FS_ENAME;
    ino = fs_lookup(dir, from, &bl, &ix); if (!ino) return FS_ENOENT;
    if (!fs_streq_ci(from, to) && fs_lookup(dir, to, 0, 0)) return FS_EEXIST;
    ino = fs_lookup(dir, from, &bl, &ix);
    fs_rdb(bl, fs_b1);
    memset(((struct fs_dent_ *)fs_b1)[ix].name, 0, 28); for (n = 0; to[n]; n++) ((struct fs_dent_ *)fs_b1)[ix].name[n] = to[n];
    fs_wrb(bl, fs_b1);
    return FS_OK;
}
static int fs_ent_less(const struct fs_ent_ *a, const struct fs_ent_ *b) {      /* folders first, then by name */
    int i;
    if (a->type != b->type) return a->type == FS_DIR;
    for (i = 0; i < 28; i++) { int x = lc((unsigned char)a->name[i]), y = lc((unsigned char)b->name[i]); if (x != y) return x < y; if (!x) break; }
    return 0;
}
static int fs_list(u32 dir, struct fs_ent_ *out, int max) {
    struct fs_ino_ *ip; u32 nb, k, i, b; struct fs_dent_ *de; int n = 0, a, c;
    if (dir == 0 || dir >= FS_NINO) return 0;
    ip = &fs_in[dir]; nb = ip->size / FS_BS;
    for (k = 0; k < nb && n < max; k++) {
        b = fs_bmap(ip, k, 0); if (!b) continue;
        fs_rdb(b, fs_b1); de = (struct fs_dent_ *)fs_b1;
        for (i = 0; i < 128 && n < max; i++) if (de[i].ino && de[i].ino < FS_NINO && fs_in[de[i].ino].type) {
            struct fs_ino_ *cp = &fs_in[de[i].ino];
            out[n].ino = de[i].ino; out[n].size = cp->size; out[n].mtime = cp->mtime; out[n].type = cp->type;
            memcpy(out[n].name, de[i].name, 28); out[n].name[27] = 0; n++;
        }
    }
    for (a = 1; a < n; a++) { struct fs_ent_ t = out[a]; c = a - 1; while (c >= 0 && fs_ent_less(&t, &out[c])) { out[c + 1] = out[c]; c--; } out[c + 1] = t; }
    return n;
}
/* ---- file contents ---- */
static int fs_read(u32 ino, void *dst, u32 max) {            /* whole file (up to max bytes); returns the length */
    struct fs_ino_ *ip; u32 len, done = 0, k = 0, b, n;
    if (ino == 0 || ino >= FS_NINO) return FS_EIO;
    ip = &fs_in[ino]; len = ip->size; if (len > max) len = max;
    while (done < len) {
        n = len - done; if (n > FS_BS) n = FS_BS;
        b = fs_bmap(ip, k++, 0);
        if (!b) memset((u8 *)dst + done, 0, n); else { fs_rdb(b, fs_b1); memcpy((u8 *)dst + done, fs_b1, n); }
        done += n;
    }
    return (int)len;
}
static int fs_write_file(u32 ino, const void *src, u32 len) {   /* replaces the whole content */
    struct fs_ino_ *ip; u32 need, extra, k, n, b, done = 0;
    if (ino == 0 || ino >= FS_NINO) return FS_EIO;
    ip = &fs_in[ino];
    need = (len + FS_BS - 1) / FS_BS; if (need > 12u + 1024u) return FS_ENOSPC;
    extra = need > 12 ? 1 : 0;
    if (fs_sb.free_blk + fs_nblocks(ip) < need + extra) return FS_ENOSPC;      /* check first, so a full disk never loses the old file */
    fs_trunc(ip);
    for (k = 0; k < need; k++) {
        b = fs_bmap(ip, k, 1); if (!b) { fs_trunc(ip); fs_put_ino(ino); fs_commit(); return FS_ENOSPC; }
        n = len - done; if (n > FS_BS) n = FS_BS;
        memset(fs_b2, 0, FS_BS); memcpy(fs_b2, (const u8 *)src + done, n);
        fs_wrb(b, fs_b2); done += n;
    }
    ip->size = len; ip->mtime = fs_time(); fs_put_ino(ino); fs_commit();
    return FS_OK;
}
static u32 fs_free_bytes(void)  { return fs_sb.free_blk * FS_BS; }
static u32 fs_total_bytes(void) { return (fs_sb.nblk - fs_sb.data_blk) * FS_BS; }

/* ---- format / mount ---- */
static int fs_format(u32 sectors) {
    u32 nblk = sectors / FS_SPB, i;
    if (nblk > FS_MAXBLK) nblk = FS_MAXBLK;
    memset(&fs_sb, 0, sizeof fs_sb);
    fs_sb.magic = 0x5346584Eu; fs_sb.version = 1; fs_sb.nblk = nblk;
    fs_sb.bm_blk = 1; fs_sb.bm_n = (nblk + 32767u) / 32768u;
    fs_sb.ino_blk = 1 + fs_sb.bm_n; fs_sb.ino_n = FS_NINO * 64u / FS_BS; fs_sb.data_blk = fs_sb.ino_blk + fs_sb.ino_n;
    if (fs_sb.data_blk + 32 > nblk) return FS_ENOSPC;
    memset(fs_bm, 0, 2 * FS_BS); memset(fs_in, 0, FS_NINO * 64u);
    for (i = 0; i < fs_sb.data_blk; i++) fs_bm[i >> 3] |= (u8)(1u << (i & 7));
    for (i = nblk; i < fs_sb.bm_n * 32768u; i++) fs_bm[i >> 3] |= (u8)(1u << (i & 7));       /* bits past the end are never free */
    fs_sb.free_blk = nblk - fs_sb.data_blk;
    fs_in[FS_ROOT].type = FS_DIR; fs_in[FS_ROOT].links = 1; fs_in[FS_ROOT].mtime = fs_time();
    for (i = 0; i < fs_sb.ino_n; i++) fs_wrb(fs_sb.ino_blk + i, (u8 *)fs_in + i * FS_BS);
    fs_dbm[0] = fs_dbm[1] = 1; fs_dsb = 1; fs_hint = fs_sb.data_blk; fs_ihint = 1; fs_bi_blk = 0;
    fs_commit();
    return FS_OK;
}
static void fs_mount_default(void) {                        /* the folders everybody expects */
    static const char *const D[6] = { "Documents", "Downloads", "Pictures", "Music", "Videos", "Desktop" };
    static const char W[] = "Welcome to Nexora OS!\n\nThis file lives on your data disk.\nYou can edit it in Notepad and save it with Ctrl+S.\n";
    int i, f; u32 doc;
    for (i = 0; i < 6; i++) fs_create(FS_ROOT, D[i], FS_DIR);
    doc = fs_lookup(FS_ROOT, "Documents", 0, 0);
    if (doc) { f = fs_create(doc, "Welcome.txt", FS_FILE); if (f > 0) fs_write_file((u32)f, W, sizeof W - 1); }
}
static void fs_init(void) {
    u32 sec, i, any = 0;
    fs_state = 0;
    sec = fs_hw_sectors();
    if (sec < 2048) return;                                  /* no data disk (or too small) */
    fs_mem();
    if (fs_rdb(0, fs_b3) < 0) return;
    memcpy(&fs_sb, fs_b3, sizeof fs_sb);
    if (fs_sb.magic == 0x5346584Eu && fs_sb.version == 1 && fs_sb.nblk <= FS_MAXBLK && fs_sb.nblk * FS_SPB <= sec && fs_sb.bm_blk == 1
        && fs_sb.ino_blk == 1 + fs_sb.bm_n && fs_sb.ino_n == FS_NINO * 64u / FS_BS && fs_sb.data_blk == fs_sb.ino_blk + fs_sb.ino_n && fs_sb.data_blk < fs_sb.nblk) {
        memset(fs_bm, 0, 2 * FS_BS);
        for (i = 0; i < fs_sb.bm_n; i++) fs_rdb(fs_sb.bm_blk + i, fs_bm + i * FS_BS);
        for (i = 0; i < fs_sb.ino_n; i++) fs_rdb(fs_sb.ino_blk + i, (u8 *)fs_in + i * FS_BS);
        fs_hint = fs_sb.data_blk; fs_ihint = 1; fs_bi_blk = 0; fs_dbm[0] = fs_dbm[1] = fs_dsb = 0;
        fs_state = fs_in[FS_ROOT].type == FS_DIR ? 1 : -1;
        return;
    }
    for (i = 0; i < FS_BS; i++) if (fs_b3[i]) { any = 1; break; }
    if (any) { fs_state = -1; return; }                      /* somebody else's disk: never touch it */
    if (fs_format(sec) == FS_OK) { fs_state = 1; fs_mount_default(); }
}

static void fs_mem(void) {
    u8 *m = FS_PTR(0);
    fs_bm = m; fs_in = (struct fs_ino_ *)(m + 8192); fs_b1 = m + 8192 + 131072; fs_b2 = fs_b1 + 4096; fs_b3 = fs_b2 + 4096; fs_bi = fs_b3 + 4096; fs_z = fs_bi + 4096;
    memset(fs_z, 0, 4096);
}
static u32 fs_time(void) { struct tm_ t; rtc_time(&t); return ((u32)(t.year - 2000) << 25) | ((u32)t.mon << 21) | ((u32)t.day << 16) | ((u32)t.h << 11) | ((u32)t.m << 5); }
static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int starts(const char *s, const char *p) { while (*p) { if (*s++ != *p++) return 0; } return 1; }
static void itoa_s(char *o, int v) { if (v < 0) { *o++ = '-'; v = -v; } u2s(o, (u32)v, 1); }
static int inrect(int px, int py, int x, int y, int w, int h) { return px >= x && px < x + w && py >= y && py < y + h; }

static void cpu_brand(char *out) {
#ifdef HOST
    host_cpu(out);
#else
    u32 a, b, c, d; int i, k = 0; char tmp[49];
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000000), "c"(0));
    if (a >= 0x80000004) {
        for (i = 0; i < 3; i++) {
            __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000002 + i), "c"(0));
            memcpy(tmp + i * 16, &a, 4); memcpy(tmp + i * 16 + 4, &b, 4);
            memcpy(tmp + i * 16 + 8, &c, 4); memcpy(tmp + i * 16 + 12, &d, 4);
        }
        tmp[48] = 0; i = 0; while (tmp[i] == ' ') i++;
        while (tmp[i]) out[k++] = tmp[i++];
        out[k] = 0;
    } else {
        __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0), "c"(0));
        memcpy(out, &b, 4); memcpy(out + 4, &d, 4); memcpy(out + 8, &c, 4); out[12] = 0;
    }
#endif
}
static void hyper_sig(char *out) {                   /* CPUID hypervisor name: KVMKVMKVM = fast, TCGTCGTCGTCG = slow software mode */
#ifdef HOST
    out[0] = 'H'; out[1] = 'O'; out[2] = 'S'; out[3] = 'T'; out[4] = 0;
#else
    u32 a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
    if (!(c & 0x80000000u)) { out[0] = 'n'; out[1] = 'o'; out[2] = 'n'; out[3] = 'e'; out[4] = 0; return; }
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x40000000), "c"(0));
    memcpy(out, &b, 4); memcpy(out + 4, &c, 4); memcpy(out + 8, &d, 4); out[12] = 0;
#endif
}
static void text_fit(const u8 *f, int x, int yb, const char *s, int maxw, u32 col, u32 a) {
    char buf[64]; int n = 0;
    buf[0] = 0;                                      /* an empty string must stay empty */
    while (s[n] && n < 60) { buf[n] = s[n]; buf[n + 1] = 0; if (text_w(f, buf) > maxw) { buf[n] = 0; if (n > 3) { buf[n - 1] = buf[n - 2] = buf[n - 3] = '.'; } break; } n++; }
    draw_text(f, x, yb, buf, col, a);
}

/* ======================================================================
 *  widgets (used on the lock screen AND on the desktop)
 * ====================================================================== */
static void wifi_icon(int x, int y, u32 col, u32 a) {
    int i; for (i = 0; i < 4; i++) { int hh = i * 5 + 5; fill_rect(x + i * 7, y + 18 - hh, 5, hh, col, a); }
}
static void bt_icon(int cx, int y, u32 col, u32 a) {
    line(cx, y, cx, y + 20, 2, col, a);
    line(cx, y, cx + 7, y + 6, 2, col, a);   line(cx + 7, y + 6, cx - 7, y + 15, 2, col, a);
    line(cx - 7, y + 5, cx + 7, y + 14, 2, col, a); line(cx + 7, y + 14, cx, y + 20, 2, col, a);
}
static void battery_icon(int x, int y) {
    rrect(x, y, 32, 16, 4, 0xFFFFFF, 230);
    rrect(x + 2, y + 2, 28, 12, 3, 0x0A1A22, 256);
    rrect(x + 3, y + 3, 21, 10, 2, 0x7CF29C, 256);
    fill_rect(x + 32, y + 5, 3, 6, 0xFFFFFF, 230);
}
static void w_status(int x, int y, int w, int h) {
    char b[24], n[12];
    panel(x, y, w, h, 18);
    draw_text(F_UI, x + 18, y + 34, "System Status", 0xFFFFFF, 245);
    fill_rect(x + 18, y + 46, w - 36, 1, 0xFFFFFF, 40);
    draw_text(F_UI, x + 18, y + 80, "Status", 0xC9CED8, 220);  text_r(F_UI, x + w - 18, y + 80, "Online", 0x7CF29C, 256);
    u2s(n, ms_now() / 60000u, 1); b[0] = 0; scat(b, n); scat(b, " min");
    draw_text(F_UI, x + 18, y + 112, "Uptime", 0xC9CED8, 220);  text_r(F_UI, x + w - 18, y + 112, b, 0xFFFFFF, 245);
    u2s(n, (u32)W, 1); b[0] = 0; scat(b, n); scat(b, "x"); u2s(n, (u32)H, 1); scat(b, n);
    draw_text(F_UI, x + 18, y + 144, "Display", 0xC9CED8, 220); text_r(F_UI, x + w - 18, y + 144, b, 0xFFFFFF, 245);
    (void)h;
}
static void w_calendar(int x, int y, int w, int h) {
    static const char *WD[7] = { "S", "M", "T", "W", "T", "F", "S" };
    struct tm_ t; char hd[40], n[12]; int cw = (w - 24) / 7, rh = (h - 96) / 6, i, first, nd;
    rtc_time(&t);
    panel(x, y, w, h, 18);
    hd[0] = 0; scat(hd, MONTHS[t.mon - 1]); scat(hd, " "); u2s(n, (u32)t.year, 1); scat(hd, n);
    draw_text(F_UI, x + 18, y + 34, hd, 0xFFFFFF, 245);
    text_r(F_UI, x + w - 16, y + 34, ">", 0xC9CED8, 220);
    text_r(F_UI, x + w - 40, y + 34, "<", 0xC9CED8, 220);
    for (i = 0; i < 7; i++) text_c(F_UI, x + 12 + i * cw + cw / 2, y + 68, WD[i], 0xAEB8BE, 220);
    first = dow(t.year, t.mon, 1); nd = dim(t.year, t.mon);
    for (i = 1; i <= nd; i++) {
        int idx = first + i - 1, col = idx % 7, row = idx / 7, cx = x + 12 + col * cw + cw / 2, yb = y + 96 + row * rh;
        if (i == t.day) disc(cx, yb - 8, 13, 0, ui_acc, ui_acc, 256);
        u2s(n, (u32)i, 1);
        text_c(F_UI, cx, yb, n, i == t.day ? 0xFFFFFF : 0xDCE4E8, 240);
    }
}
static void w_network(int x, int y, int w, int h) {
    panel(x, y, w, h, 18);
    draw_text(F_UI, x + 18, y + 34, "Network", 0xFFFFFF, 245);
    fill_rect(x + 18, y + 46, w - 36, 1, 0xFFFFFF, 40);
    wifi_icon(x + 20, y + 62, ui_acc, 256);
    draw_text(F_UI, x + 62, y + 82, "Wi-Fi", 0xFFFFFF, 245);
    draw_text(F_UI, x + 18, y + 118, "Not connected", 0xC9CED8, 230);
    draw_text(F_UI, x + 18, y + 146, "No driver yet", ui_dark ? 0x8E99A2 : 0xE6ECEF, 220);
    (void)h;
}

/* ======================================================================
 *  PASSWORD / LOCK SCREEN (2 steps: 1 = widgets + "press Enter", 2 = password)
 * ====================================================================== */
static void login_rect(int *x, int *y, int *w, int *h) { *x = W / 2 - 330; *y = H / 2 - 132; *w = 660; *h = 450; }
static void draw_avatar_name(int cx, int ay) {
    disc(cx, ay, 66, 62, 0xFFFFFF, 0xFFFFFF, 120);
    disc(cx, ay, 58, 0, 0x4C8DFF, 0x35D0FF, 256);
    disc(cx, ay - 12, 15, 0, 0xFFFFFF, 0xFFFFFF, 245);
    rrect(cx - 32, ay + 12, 64, 36, 18, 0xFFFFFF, 245);
    text_c_sh(F_BIG, cx, ay + 58 + 52, uname, 0xFFFFFF, 256);
}
static void draw_login(int shake, int npw, int msg) {
    int cx = W / 2, ty = H / 2 - 120, ay = ty + 62, fx, fy, fw = 440, i, vis, from;
    int rx, ry, rw, rh; login_rect(&rx, &ry, &rw, &rh);
    restore(rx, ry, rw, rh);
    draw_avatar_name(cx, ay);
    /* password field (moved lower) */
    fx = cx - fw / 2 + shake; fy = ty + 272;
    rrect(fx, fy, fw, 58, 29, 0xFFFFFF, 70);
    rrect(fx + 1, fy + 1, fw - 2, 56, 28, 0x0B1018, 130);
    if (npw == 0) draw_text(F_UI, fx + 30, fy + 37, "Password", 0xFFFFFF, 150);
    vis = npw > 12 ? 12 : npw; from = npw - vis;
    for (i = 0; i < vis; i++) diamond(fx + 38 + i * 28, fy + 29, 9, 0xFFFFFF, 256);   /* diamonds, not dots */
    (void)from;
    disc(fx + fw - 31, fy + 29, 23, 0, ui_dark ? 0x35E0D8 : 0x4C8DFF, ui_dark ? 0x1AA6B8 : 0x3466D6, 256);
    text_c(F_BIG, fx + fw - 31, fy + 29 + 12, ">", ui_dark ? 0x06141A : 0xFFFFFF, 256);
    if (msg == 1 || msg == 2) {
        const char *m = (msg == 1) ? "Incorrect password. Try again." : "Welcome!";
        int pw = text_w(F_UI, m) + 44;
        rrect(cx - pw / 2, fy + 76, pw, 40, 20, msg == 1 ? 0xB3261E : 0x1E8E3E, 235);
        text_c(F_UI, cx, fy + 103, m, 0xFFFFFF, 256);
    } else {
        text_c_sh(F_UI, cx, fy + 100, "Type your password and press Enter", 0xFFFFFF, 200);
    }
}
static void lock_common(void) {
    memcpy(BACK, WALL, (unsigned)W * H * 4);
    cv = BACK;
    if (WALL != WALL_D) { ui_dark = 1; ui_acc = ACC1[accent]; gl_fill = 118; gl_edge = 64; }   /* night: same look as desktop */
    else                { ui_dark = 0; ui_acc = ACC1[accent]; gl_fill = 76;  gl_edge = 60; }   /* desert: transparent glass */
    clock_panel();
    corner_brand(44, H - 100);
    text_sh(F_UI, W - 190, H - 48, "Nexora OS  v1.0", 0xFFFFFF, 220);
}
static void compose_lock1(void) {
    int cx = W / 2, ay = H / 2 - 70, px = cx - 175, py = ay + 150;
    lock_common();
    w_status(56, 56, 300, 170);
    w_calendar(56, 240, 300, 270);
    w_network(56, 524, 300, 160);
    draw_avatar_name(cx, ay);
    rrect(px, py, 350, 58, 29, 0xFFFFFF, 80);
    rrect(px + 1, py + 1, 348, 56, 28, 0x0B1018, gl_fill);
    text_c(F_UI, cx, py + 37, "Press Enter to unlock", 0xFFFFFF, 245);
}
static void compose_lock2(void) { lock_common(); draw_login(0, 0, 0); }
static void lock_screen(void) {
    char pw[24]; int n = 0, k, lastm = -1, rx, ry, rw, rh; u32 tc = 0;
    login_rect(&rx, &ry, &rw, &rh);
    WALL = wp_wall();                                       /* same wallpaper as the desktop */
    memcpy(SCR, BACK, (unsigned)W * H * 4);
    compose_lock1();
    crossfade(500);
    SNAP("lock1");
    mouse_reset();
    while (plat_key() >= 0) { }                             /* flush old key presses */
    kb_shift = 0; kb_ext = 0;
    for (;;) {                                              /* step 1: wait for Enter */
        int c; mouse_drain(); c = key_char();
        if (c == 10 || mclick) break;
        idle_build(4);
        if (c) last_input = ms_now();
        if (autooff_lvl && ms_now() - last_input > (u32)ALO[autooff_lvl] * 60000u) power_off();
        if (ms_now() - tc > 400) {
            struct tm_ t; tc = ms_now(); rtc_time(&t);
            if (lastm >= 0 && t.m != lastm) redraw_clock();
            lastm = t.m;
        }
        plat_wait(8);
    }
    mclick = 0;
    memcpy(SCR, BACK, (unsigned)W * H * 4);                 /* step 2: password screen */
    compose_lock2();
    crossfade(300);
    SNAP("lock2");
    for (;;) {
        int c; mouse_drain(); c = key_char();
        mclick = 0;
        idle_build(4);
        if (c) last_input = ms_now();
        if (autooff_lvl && ms_now() - last_input > (u32)ALO[autooff_lvl] * 60000u) power_off();
        if (c == 8 && n > 0) { n--; draw_login(0, n, 0); present(rx, ry, rw, rh); }
        else if (c == 27)    { n = 0; draw_login(0, n, 0); present(rx, ry, rw, rh); }
        else if (c >= 32 && c < 127 && n < 20) {
            pw[n++] = (char)c; draw_login(0, n, 0); present(rx, ry, rw, rh);
            if (n == 5) SNAP("lock2_typing");
        } else if (c == 10) {
            pw[n] = 0;
            { const char *p = upass; int ok = (n == (int)slen(p)); for (k = 0; ok && k < n; k++) if (pw[k] != p[k]) ok = 0;
              if (ok) {
                  draw_login(0, n, 2); present(rx, ry, rw, rh);
                  SNAP("lock2_ok"); plat_wait(250); return;
              } }
            { static const s8 sh[] = { -18, 18, -14, 14, -9, 9, -4, 4, 0 };
              for (k = 0; k < 9; k++) { u32 f0 = ms_now(); draw_login(sh[k], n, 1); present(rx, ry, rw, rh); frame_wait(f0, 32); } }
            n = 0; draw_login(0, 0, 1); present(rx, ry, rw, rh);
            SNAP("lock2_wrong");
        }
        if (ms_now() - tc > 400) {
            struct tm_ t; tc = ms_now(); rtc_time(&t);
            if (lastm >= 0 && t.m != lastm) redraw_clock();
            lastm = t.m;
        }
        plat_wait(8);
    }
}

/* ======================================================================
 *  SCENE 4 : DESKTOP  (top bar, widgets, windows, start menu, taskbar, apps)
 * ====================================================================== */
#define NAPPS 8
#define NDOCK 6                          /* only the first 6 apps get a dock icon, all of them are in the Start menu */
#define TB_DESK 12                      /* taskbar hit id of the Desktop button (0..NAPPS-1 are the apps) */
static int aw_ = 780, ah_ = 520;                  /* window size of the app that is open (Settings is bigger) */
#define AW aw_
#define AH ah_
static const char *APPN[NAPPS] = { "Explorer", "Notepad", "Calculator", "Terminal", "Settings", "Task Manager", "Paint", "Snake" };
static const char *APPS[NAPPS] = { "Files", "Notepad", "Calc", "Terminal", "Settings", "Tasks", "Paint", "Snake" };
static const u32 IC1[NAPPS] = { 0x4FA3FF, 0xFFC371, 0x7CF29C, 0x3A3F4A, 0xFF7AA8, 0x5CE1C6, 0xFF8A65, 0x81C784 };
static const u32 IC2[NAPPS] = { 0x2B6BE0, 0xF08A24, 0x1FA2A0, 0x0E1014, 0x7A5CFF, 0x1E7F9C, 0xD84315, 0x2E7D32 };

/* ---- desktop state ---- */
static int open_app = -1, menu_open = 1, ax, ay, drag, dgx, dgy, hov_menu = -1, hov_tb = -1;
static int sfocus, want_lock;
static char sbuf[24]; static int sn;
static int dr_x, dr_y, dr_w, dr_h;                       /* last drawn app window (for erasing) */
/* notepad */
/* terminal */
#define TL_N 13
static char tl[TL_N][96]; static int tln; static char tin[72]; static int tinn;
/* calculator */
static s32 cacc, cval; static int cop, cnew = 1, cerr;

/* ---- geometry ---- */
static void lb_geom(int *cx, int *cy, int *r) { *cx = 56 + 62; *cy = H - 112; *r = 62; }
static void menu_rect(int *x, int *y, int *w, int *h) { *x = 56; *w = 290; *h = NAPPS * 64 + 24; *y = (H - 112 - 62 + 24) - *h; }
static void tb_rect(int *x, int *y, int *w, int *h) { *w = 1540; if (*w > W - 360) *w = W - 360; *x = (W - *w) / 2; *y = H - 140; *h = 96; }
static void tb_search(int *x, int *y, int *w, int *h) { int px, py, pw, ph; tb_rect(&px, &py, &pw, &ph); *x = px + 140; *y = py + 22; *w = 250; *h = 52; }
static void tb_icon(int i, int *cx, int *cy) { int px, py, pw, ph; tb_rect(&px, &py, &pw, &ph); *cx = px + 414 + 43 + i * 86; *cy = py + 34; }
static void tb_tog(int i, int *cx, int *cy)  { int px, py, pw, ph; tb_rect(&px, &py, &pw, &ph); *cx = px + 950 + 52 + i * 104; *cy = py + 36; }
static void tb_sld(int i, int *x, int *y)    { int px, py, pw, ph; tb_rect(&px, &py, &pw, &ph); *x = px + 1174 + i * 124 + 13; *y = py + 36; }   /* track is 98 px wide */
static void tb_desk(int *cx, int *cy)        { int px, py, pw, ph; tb_rect(&px, &py, &pw, &ph); *cx = px + 1438 + 48; *cy = py + 34; }
/* what is under (qx,qy): 0..5 app, 12 desktop, 6 search, 7 clock, 8/9 toggles, 10/11 sliders, -1 nothing */
static int tb_hit(int qx, int qy) {
    int px, py, pw, ph, rx;
    tb_rect(&px, &py, &pw, &ph);
    if (!inrect(qx, qy, px, py, pw, ph)) return -1;
    rx = qx - px;
    if (rx < 120) return 7;
    if (rx >= 140 && rx < 390) return (qy >= py + 22 && qy < py + 74) ? 6 : -1;
    if (rx >= 414 && rx < 930) return (rx - 414) / 86;
    if (rx >= 950 && rx < 1158) return 8 + (rx - 950) / 104;
    if (rx >= 1174 && rx < 1422) return 10 + (rx - 1174) / 124;
    if (rx >= 1438) return TB_DESK;
    return -1;
}

/* ---- icons ---- */
static void app_icon(int i, int cx, int cy, int r) {
    disc(cx, cy, r, 0, IC1[i], IC2[i], 256);
    disc(cx, cy, r, r - 3, 0xFFFFFF, 0xFFFFFF, 55);
    switch (i) {
    case 0:
        rrect(cx - 13, cy - 11, 13, 9, 3, 0xFFD36E, 256);
        rrect(cx - 13, cy - 6, 26, 18, 4, 0xFFE08F, 256);
        break;
    case 1:
        rrect(cx - 10, cy - 13, 20, 26, 3, 0xFFFFFF, 250);
        fill_rect(cx - 6, cy - 6, 12, 2, 0xC77B1E, 256); fill_rect(cx - 6, cy, 12, 2, 0xC77B1E, 256); fill_rect(cx - 6, cy + 6, 8, 2, 0xC77B1E, 256);
        break;
    case 2: {
        int a, b;
        rrect(cx - 11, cy - 13, 22, 26, 3, 0xFFFFFF, 250);
        fill_rect(cx - 8, cy - 10, 16, 6, 0x1FA2A0, 256);
        for (a = 0; a < 3; a++) for (b = 0; b < 2; b++) fill_rect(cx - 8 + a * 6, cy - 1 + b * 7, 4, 4, 0x6B7A84, 256);
        break; }
    case 3:
        text_c(F_BIG, cx, cy + 12, ">_", 0x7CF29C, 256);
        break;
    case 6:
        rrect(cx + 1, cy - 14, 8, 17, 3, 0xFFFFFF, 250); disc(cx - 5, cy + 7, 7, 0, 0xFFD54F, 0xFFB300, 256);
        break;
    case 7:
        rrect(cx - 13, cy + 3, 10, 10, 3, 0xFFFFFF, 250); rrect(cx - 4, cy - 3, 10, 10, 3, 0xFFFFFF, 250); rrect(cx + 4, cy - 12, 10, 10, 3, 0xFFFFFF, 250); fill_rect(cx + 10, cy - 9, 2, 2, 0x2E7D32, 256);
        break;
    case 5:
        fill_rect(cx - 14, cy + 2, 6, 12, 0xFFFFFF, 250); fill_rect(cx - 4, cy - 8, 6, 22, 0xFFFFFF, 250); fill_rect(cx + 6, cy - 14, 6, 28, 0xFFFFFF, 250);
        break;
    default:
        disc(cx, cy, 12, 7, 0xFFFFFF, 0xFFFFFF, 250);
        fill_rect(cx - 3, cy - 17, 6, 7, 0xFFFFFF, 250); fill_rect(cx - 3, cy + 10, 6, 7, 0xFFFFFF, 250);
        fill_rect(cx - 17, cy - 3, 7, 6, 0xFFFFFF, 250); fill_rect(cx + 10, cy - 3, 7, 6, 0xFFFFFF, 250);
        break;
    }
}

/* ---- top bar ---- */
static void topbar(void) {
    struct tm_ t; char ts[12], ap[4], full[20]; int rx = W - 24, nx;
    rtc_time(&t); time_str(&t, ts, ap);
    full[0] = 0; scat(full, ts); if (ap[0]) { scat(full, " "); scat(full, ap); }
    fill_rect(0, 0, W, 48, 0x03060A, 150);
    fill_rect(0, 48, W, 1, ACC2[accent], 46);
    draw_logo(18, 7, 30, 35, 256);
    nx = draw_text(F_UI, 60, 32, "NEXORA OS", 0xFFFFFF, 245);
    draw_text(F_UI, nx + 36, 32, "v1.0", 0xAEB8BE, 220);
    text_r(F_UI, rx, 32, full, 0xFFFFFF, 250);
    rx -= text_w(F_UI, full) + 34;
    battery_icon(rx - 35, 16);
    rx -= 35 + 30;
    wifi_icon(rx - 26, 15, 0xFFFFFF, 240);
    rx -= 26 + 30;
    bt_icon(rx - 4, 14, 0xFFFFFF, 240);
}

/* ---- window frames (concept style: title left, controls right) ---- */
static void win_controls(int x, int y, int w) {
    int cy = y + 22;
    fill_rect(x + w - 92, cy + 4, 12, 2, 0xFFFFFF, 220);
    fill_rect(x + w - 60, cy - 6, 12, 2, 0xFFFFFF, 220); fill_rect(x + w - 60, cy + 4, 12, 2, 0xFFFFFF, 220);
    fill_rect(x + w - 60, cy - 6, 2, 12, 0xFFFFFF, 220); fill_rect(x + w - 50, cy - 6, 2, 12, 0xFFFFFF, 220);
    line(x + w - 28, cy - 6, x + w - 16, cy + 6, 2, 0xFFFFFF, 230);
    line(x + w - 28, cy + 6, x + w - 16, cy - 6, 2, 0xFFFFFF, 230);
}
static void win_frame(int x, int y, int w, int h, const char *title, u32 fill) {
    rrect(x, y, w, h, 14, ACC2[accent], 70);
    rrect(x + 1, y + 1, w - 2, h - 2, 13, THB[win_theme], fill);
    fill_rect(x + 12, y + 44, w - 24, 1, 0xFFFFFF, 36);
    draw_text(F_UI, x + 18, y + 30, title, 0xDDE6EA, 235);
    win_controls(x, y, w);
}
/* ---- the static desktop (everything that never changes between clicks) ---- */
static void build_desk(void) {
    memcpy(BACK, WALL, (unsigned)W * H * 4);
    cv = BACK; ui_dark = 1; ui_acc = ACC1[accent];
    topbar();
    if (show_w) {
        w_status(W - 276, 68, 250, 170);
        w_calendar(W - 276, 252, 250, 246);
        w_network(W - 276, 512, 250, 160);
    }
}

/* ---- start menu / logo button / taskbar ---- */
static void draw_menu(void) {
    int x, y, w, h, i; menu_rect(&x, &y, &w, &h);
    panel(x, y, w, h, 22);
    for (i = 0; i < NAPPS; i++) {
        int iy = y + 12 + i * 64, sel = (open_app == i), hv = (hov_menu == i);
        if (sel || hv) {
            rrect(x + 8, iy, w - 16, 56, 14, ui_acc, sel ? 230 : 130);
            rrect(x + 10, iy + 2, w - 20, 52, 12, 0x0A1D24, 235);
        }
        app_icon(i, x + 40, iy + 28, 22);
        draw_text(F_UI, x + 78, iy + 36, APPN[i], 0xFFFFFF, 250);
        draw_text(F_UI, x + w - 34, iy + 36, ">", 0xAEB8BE, 220);
    }
}
static void lb_rect(int *x, int *y, int *w, int *h) { int cx, cy, r; lb_geom(&cx, &cy, &r); *x = cx - r - 10; *y = cy - r - 10; *w = 2 * r + 20; *h = 2 * r + 20; }
static void draw_logo_btn(void) {
    int cx, cy, r; lb_geom(&cx, &cy, &r);
    disc(cx, cy, r + 8, r, ui_acc, ui_acc, menu_open ? 110 : 55);
    disc(cx, cy, r, 0, 0x0A2229, 0x04121A, 245);
    disc(cx, cy, r, r - 4, ui_acc, dimc(ui_acc, 170), 256);
    draw_logo(cx - 26, cy - 30, 52, 60, 256);
}
static void draw_taskbar(void) {
    int px, py, pw, ph, i, cx, cy, sx, sy, sw, sh; struct tm_ t;
    static const short DV[5] = { 120, 402, 906, 1130, 1394 };
    tb_rect(&px, &py, &pw, &ph);
    panel(px, py, pw, ph, 48);
    rrect(px + 70, py, pw - 140, 2, 1, ui_acc, 200);                 /* glowing edges like the concept */
    rrect(px + 70, py + ph - 2, pw - 140, 2, 1, ui_acc, 110);
    for (i = 0; i < 5; i++) fill_rect(px + DV[i], py + 20, 1, 56, 0xFFFFFF, 40);
    /* analog clock button */
    cx = px + 60; cy = py + 48; rtc_time(&t);
    if (hov_tb == 7) disc(cx, cy, 34, 0, 0xFFFFFF, 0xFFFFFF, 28);
    disc(cx, cy, 30, 0, 0x0B242B, 0x08161C, 240);
    disc(cx, cy, 30, 28, ui_acc, ui_acc, 220);
    {
        int am = t.m * 1024 / 60, ah = ((t.h % 12) * 60 + t.m) * 1024 / 720;
        line(cx, cy, cx + isin(ah) * 13 / 1024, cy - icos(ah) * 13 / 1024, 3, 0xFFFFFF, 256);
        line(cx, cy, cx + isin(am) * 21 / 1024, cy - icos(am) * 21 / 1024, 2, 0xFFFFFF, 256);
        disc(cx, cy, 3, 0, ui_acc, ui_acc, 256);
    }
    /* search bar */
    tb_search(&sx, &sy, &sw, &sh);
    rrect(sx, sy, sw, sh, 26, sfocus ? ui_acc : 0xFFFFFF, sfocus ? 230 : (hov_tb == 6 ? 110 : 60));
    rrect(sx + 1, sy + 1, sw - 2, sh - 2, 25, 0x06121A, 225);
    disc(sx + 25, sy + 24, 9, 6, 0xFFFFFF, 0xFFFFFF, 235);
    line(sx + 31, sy + 30, sx + 38, sy + 37, 3, 0xFFFFFF, 256);
    if (!sn) draw_text(F_UI, sx + 54, sy + 34, "Search apps...", 0x8E99A2, 230);
    else {
        int tx = draw_text(F_UI, sx + 54, sy + 34, sbuf, 0xFFFFFF, 250), m = -1;
        for (i = 0; i < NAPPS && m < 0; i++) { int k = 0; while (k < sn && lc(APPN[i][k]) == lc(sbuf[k])) k++; if (k == sn) m = i; }
        if (sfocus) fill_rect(tx + 2, sy + 14, 2, 24, 0xFFFFFF, 230);
        if (m >= 0 && text_w(F_UI, APPN[m]) < sw - 54 - (tx - sx - 54) - 40) text_r(F_UI, sx + sw - 18, sy + 34, APPN[m], ui_acc, 240);
    }
    if (sfocus && !sn) fill_rect(sx + 54, sy + 14, 2, 24, 0xFFFFFF, 230);
    /* apps */
    for (i = 0; i < NDOCK; i++) {
        tb_icon(i, &cx, &cy);
        if (hov_tb == i) rrect(cx - 41, py + 6, 82, 84, 16, 0xFFFFFF, 28);
        app_icon(i, cx, cy, 26);
        if (show_names) text_c(F_UI, cx, py + 86, APPS[i], 0xFFFFFF, 235);
        if (open_app == i) rrect(cx - 10, py + 2, 20, 3, 1, ui_acc, 256);
    }
    /* toggle switches */
    for (i = 0; i < 2; i++) {
        int on = i ? clock24 : show_w;
        tb_tog(i, &cx, &cy);
        rrect(cx - 26, cy - 14, 52, 28, 14, on ? ui_acc : 0x3A4650, 256);
        disc(cx + (on ? 12 : -12), cy, 10, 0, 0xFFFFFF, 0xFFFFFF, 256);
        text_c(F_UI, cx, py + 86, i ? "24h" : "Widgets", 0xFFFFFF, 235);
    }
    /* sliders: mouse speed + glass opacity */
    for (i = 0; i < 2; i++) {
        int v = i ? glass_lvl : mspeed, kx;
        tb_sld(i, &sx, &sy);
        kx = sx + v * 98 / 4;
        rrect(sx, sy - 3, 98, 6, 3, 0xFFFFFF, 70);
        rrect(sx, sy - 3, kx - sx + 2, 6, 3, ui_acc, 256);
        disc(kx, sy, 11, 0, 0xFFFFFF, 0xFFFFFF, 256);
        disc(kx, sy, 5, 0, ui_acc, ui_acc, 256);
        text_c(F_UI, sx + 49, py + 86, i ? "Glass" : "Speed", 0xFFFFFF, 235);
    }
    /* desktop button */
    tb_desk(&cx, &cy);
    if (hov_tb == TB_DESK) rrect(cx - 44, py + 6, 88, 84, 16, 0xFFFFFF, 28);
    rrect(cx - 15, cy - 11, 30, 22, 5, ui_acc, 256);
    rrect(cx - 12, cy - 8, 24, 16, 3, 0x08161C, 256);
    text_c(F_UI, cx, py + 86, "Desktop", 0xFFFFFF, 235);
}

/* ---- applications ---- */
static void term_print(const char *s) {
    int i;
    if (tln == TL_N) { int r; for (r = 1; r < TL_N; r++) for (i = 0; i < 96; i++) tl[r - 1][i] = tl[r][i]; tln--; }
    for (i = 0; s[i] && i < 90; i++) tl[tln][i] = s[i];
    tl[tln][i] = 0; tln++;
}
static void term_init(void) {
    tln = 0; tinn = 0; tin[0] = 0;
    term_print("Nexora OS Terminal v1.0");
    term_print("Type 'help' to see the commands.");
}
static void launch(int i);
static void pt_init(void);
static void sn_new(void);
static int pt_ready, sn_len, sn_state;
static void term_exec(void) {
    char out[96]; struct tm_ t; char a[16], ap[4];
    out[0] = 0; scat(out, "nexora> "); scat(out, tin); term_print(out);
    if (!tinn) { }
    else if (streq(tin, "help")) { term_print("help clear ver time date cpu res lock"); term_print("echo <text>  notepad calc files settings taskmgr exit"); }
    else if (streq(tin, "clear")) { tln = 0; }
    else if (streq(tin, "ver")) term_print("Nexora OS v1.0 (32-bit, BIOS legacy)");
    else if (streq(tin, "time")) { rtc_time(&t); time_str(&t, out, ap); scat(out, " "); scat(out, ap); term_print(out); }
    else if (streq(tin, "date")) { rtc_time(&t); date_str(&t, out); u2s(a, (u32)t.year, 1); scat(out, " "); scat(out, a); term_print(out); }
    else if (streq(tin, "cpu")) { cpu_brand(out); term_print(out); }
    else if (streq(tin, "res")) { u2s(a, (u32)W, 1); out[0] = 0; scat(out, a); scat(out, " x "); u2s(a, (u32)H, 1); scat(out, a); term_print(out); }
    else if (streq(tin, "lock")) want_lock = 1;
    else if (starts(tin, "echo ")) term_print(tin + 5);
    else if (streq(tin, "notepad")) launch(1);
    else if (streq(tin, "calc")) launch(2);
    else if (streq(tin, "files")) launch(0);
    else if (streq(tin, "settings")) launch(4);
    else if (streq(tin, "taskmgr") || streq(tin, "tasks")) launch(5);
    else if (streq(tin, "exit")) open_app = -1;
    else term_print("Unknown command. Type 'help'.");
    tinn = 0; tin[0] = 0;
}
static void calc_apply(void) {
    s32 a = cacc < 0 ? -cacc : cacc, b = cval < 0 ? -cval : cval;
    switch (cop) {
    case '+': cacc += cval; break;
    case '-': cacc -= cval; break;
    case '*': if (b && a > 999999999 / b) cerr = 1; else cacc *= cval; break;
    case '/': if (cval == 0) cerr = 1; else cacc /= cval; break;
    default: cacc = cval; break;
    }
    if (cacc > 999999999 || cacc < -999999999) cerr = 1;
}
static void calc_key(int k) {
    if (k == 'C') { cacc = cval = 0; cop = 0; cnew = 1; cerr = 0; return; }
    if (cerr) { if (k >= '0' && k <= '9') { cerr = 0; cacc = cval = 0; cop = 0; cnew = 1; } else return; }
    if (k >= '0' && k <= '9') { if (cnew) { cval = 0; cnew = 0; } if (cval < 100000000) cval = cval * 10 + (k - '0'); return; }
    if (k == '<') { cval /= 10; return; }
    if (k == '=') { if (cop) { calc_apply(); cval = cacc; cop = 0; } cnew = 1; return; }
    if (cop && !cnew) { calc_apply(); cval = cacc; } else if (!cop) cacc = cval;
    cop = k; cnew = 1;
}
static const char CB[4][4] = { { '7', '8', '9', '/' }, { '4', '5', '6', '*' }, { '1', '2', '3', '-' }, { 'C', '0', '=', '+' } };
#define CBW 100
#define CBH 62
#define CBG 12

/* ======================================================================
 *  Explorer + Notepad : real files on the data disk (NXFS)
 * ====================================================================== */
#define CTRL(ch) (0x200 + ((ch) - 'a'))
#define NP_MAX   24000
#define npbuf    ((char *)FS_PTR(0x50000))      /* the text (24 KB) */
#define NPLS     ((int *)FS_PTR(0x58000))       /* line starts */
#define NP_TMP   ((u8 *)FS_PTR(0x60000))        /* scratch for loading a file */
#define EX_E     ((struct fs_ent_ *)FS_PTR(0x30000))
#define EX_CLIP  ((u8 *)FS_PTR(0x40000))        /* copy / paste buffer (64 KB) */
#define EX_MAXE  200
#define EX_ROWS  10
#ifdef HOST
#define EX_DBL 450u
#else
#define EX_DBL 500u
#endif
#define EX_RY0   166
#define EX_RH    38
static void dyn_redraw(void);
static void fmt_mb(char *o, u32 bytes);
static void ex_load(void);
static const char *pt_load(u32 ino, const char *name, u32 dir);
static int has_nxp(const char *n);

static const char *fs_err(int r) {
    return r == FS_EEXIST ? "That name already exists" : r == FS_ENAME ? "Invalid name" : r == FS_ENOSPC ? "The disk is full"
         : r == FS_ENOINO ? "Too many files" : r == FS_ENOENT ? "Not found" : "Disk error";
}
static void fs_btn(int x, int y, int w, const char *l, int on, u32 col) {
    rrect(x, y, w, 34, 8, on && col ? col : 0xFFFFFF, on ? (col ? 235 : 30) : 10);
    text_c(F_UI, x + w / 2, y + 24, l, on ? 0xFFFFFF : 0x6C7A84, on ? 250 : 200);
}
static void fmt_size(char *o, u32 b) {
    char n[12]; o[0] = 0;
    if (b < 1024) { u2s(n, b, 1); scat(o, n); scat(o, " B"); }
    else if (b < 1048576u) { u2s(n, (b + 1023) >> 10, 1); scat(o, n); scat(o, " KB"); }
    else fmt_mb(o, b);
}
static void fmt_date(char *o, u32 m) {
    char n[12]; o[0] = 0;
    if (!m) { scat(o, "-"); return; }
    u2s(n, 2000 + (m >> 25), 4); scat(o, n); scat(o, "-"); u2s(n, (m >> 21) & 15, 2); scat(o, n); scat(o, "-"); u2s(n, (m >> 16) & 31, 2); scat(o, n);
    scat(o, "  "); u2s(n, (m >> 11) & 31, 2); scat(o, n); scat(o, ":"); u2s(n, (m >> 5) & 63, 2); scat(o, n);
}

/* ---------------------------------------------------------------- Notepad */
static int nplen, np_dirty, np_mode, np_scroll, np_warn, np_edn, np_fresh;
static u32 np_ino, np_dir = FS_ROOT;
static char np_name[28], np_ed[32];
static const char *np_msg = "";
static const char *NP_BL[4] = { "New", "Open", "Save", "Save as" };
static const int   NP_BW[4] = { 70, 80, 80, 110 };

static void np_new(void) {
    u32 d;
    nplen = 0; np_ino = 0; np_name[0] = 0; np_dirty = 0; np_scroll = 0; np_warn = 0; np_msg = "";
    d = fs_state == 1 ? fs_lookup(FS_ROOT, "Documents", 0, 0) : 0;
    np_dir = d ? d : FS_ROOT;
}
static const char *np_load(u32 ino, const char *name, u32 dir) {        /* returns an error text, or 0 when the file is now open */
    int n, i, o = 0;
    if (np_dirty) return "Notepad has unsaved changes. Save them first";
    if (fs_in[ino].size > NP_MAX) return "File is too big for Notepad (max 24 KB)";
    n = fs_read(ino, NP_TMP, NP_MAX);
    if (n < 0) return "Disk error";
    for (i = 0; i < n; i++) {
        u8 ch = NP_TMP[i];
        if (ch == 13) continue;
        if (ch == 9) ch = ' ';
        if (ch != 10 && (ch < 32 || ch > 126)) return "Not a text file";
        npbuf[o++] = (char)ch;
    }
    nplen = o; np_ino = ino; np_dir = dir; np_dirty = 0; np_scroll = 0; np_warn = 0; np_msg = "";
    for (i = 0; i < 27 && name[i]; i++) np_name[i] = name[i];
    np_name[i] = 0;
    return 0;
}
static void np_commit(void) {                                           /* Save as: the name box was confirmed */
    int r; u32 ino;
    np_ed[np_edn] = 0;
    r = fs_create(np_dir, np_ed, FS_FILE);
    if (r == FS_EEXIST) {
        ino = fs_lookup(np_dir, np_ed, 0, 0);
        if (!ino || fs_in[ino].type != FS_FILE) { np_msg = "A folder already has that name"; return; }
        r = (int)ino;
    } else if (r < 0) { np_msg = fs_err(r); return; }
    ino = (u32)r;
    r = fs_write_file(ino, npbuf, (u32)nplen);
    if (r < 0) { np_msg = fs_err(r); return; }
    np_ino = ino; np_dirty = 0; np_mode = 0; np_warn = 0; np_msg = "Saved";
    { int i; for (i = 0; i < 27 && np_ed[i]; i++) np_name[i] = np_ed[i]; np_name[i] = 0; }
    ex_load();
}
static void np_save(int as) {
    if (fs_state != 1) { np_msg = "No data disk"; return; }
    np_warn = 0;
    if (!as && np_ino && fs_lookup(np_dir, np_name, 0, 0) == np_ino) {       /* the file is still there: just overwrite it */
        int r = fs_write_file(np_ino, npbuf, (u32)nplen);
        if (r < 0) np_msg = fs_err(r); else { np_dirty = 0; np_msg = "Saved"; ex_load(); }
        return;
    }
    np_mode = 1; np_ed[0] = 0; scat(np_ed, np_name[0] ? np_name : "Untitled.txt"); np_edn = slen(np_ed); np_msg = ""; np_fresh = 1;
}
static void np_edit_key(int c) {
    if (c == 27) { np_mode = 0; np_msg = ""; }
    else if (c == 10) np_commit();
    else if (c == 8) { np_fresh = 0; if (np_edn) np_ed[--np_edn] = 0; }
    else if (c >= 32 && c < 127) { if (np_fresh) { np_edn = 0; np_ed[0] = 0; } if (np_edn < 27) { np_ed[np_edn++] = (char)c; np_ed[np_edn] = 0; } np_fresh = 0; }
}
static int np_key(int c) {                                              /* 0 nothing, 1 redraw, 2 already redrawn */
    int vis = 15;
    if (c == CTRL('s')) { np_save(0); return 1; }
    if (c == CTRL('n')) { np_warn = 0; np_new(); return 1; }
    if (c == CTRL('o')) { launch(0); return 2; }
    if (c == 0x110) { np_scroll++; return 1; }
    if (c == 0x111) { if (np_scroll) np_scroll--; return 1; }
    if (c == 0x112) { np_scroll += vis; return 1; }
    if (c == 0x113) { np_scroll -= vis; if (np_scroll < 0) np_scroll = 0; return 1; }
    if (c == 8) { if (nplen) { nplen--; np_dirty = 1; np_scroll = 0; np_msg = ""; } return 1; }
    if (c == 10 || (c >= 32 && c < 127)) {
        if (nplen >= NP_MAX - 1) { np_msg = "Notepad is full (24 KB)"; return 1; }
        npbuf[nplen++] = (char)c; np_dirty = 1; np_scroll = 0; np_warn = 0; np_msg = ""; return 1;
    }
    return 0;
}
static int np_click(int rx, int ry) {
    int i, bx = 16;
    if (ry < 52 || ry >= 86) return 1;
    if (np_mode) {
        if (inrect(rx, ry, AW - 196, 52, 80, 34)) np_commit();
        else if (inrect(rx, ry, AW - 108, 52, 90, 34)) { np_mode = 0; np_msg = ""; }
        return 1;
    }
    for (i = 0; i < 4; i++) {
        if (rx >= bx && rx < bx + NP_BW[i]) {
            if (i == 0) {
                if (np_dirty && !np_warn) { np_warn = 1; np_msg = "Unsaved changes. Click New again to discard them"; }
                else np_new();
            } else if (i == 1) { launch(0); return 2; }
            else np_save(i == 3);
            break;
        }
        bx += NP_BW[i] + 8;
    }
    return 1;
}
static void app_notepad(void) {
    int x = ax + 16, y = ay + 94, w = AW - 32, h = AH - 94 - 34, i, pad = 16, maxw = w - 2 * pad - 14, lh = 30;
    int vis = (h - 2 * pad) / lh, nl = 0, lx = 0, k, bx = x, ms, first, ln;
    int *ls = NPLS; char tmp[200]; char n[12], st[64];
    if (np_mode) {
        rrect(x, ay + 52, w, 34, 8, ui_acc, 40);
        draw_text(F_UI, x + 14, ay + 76, "Save as:", 0xDDE6EA, 245);
        rrect(x + 110, ay + 55, w - 110 - 196, 28, 6, 0x04080B, 230);
        k = draw_text(F_UI, x + 120, ay + 76, np_ed, 0xFFFFFF, 250);
        fill_rect(k + 1, ay + 59, 2, 20, ui_acc, 256);
        fs_btn(ax + AW - 196, ay + 52, 80, "Save", 1, 0);
        fs_btn(ax + AW - 108, ay + 52, 90, "Cancel", 1, 0);
    } else {
        for (i = 0; i < 4; i++) { fs_btn(bx, ay + 52, NP_BW[i], NP_BL[i], i != 2 || fs_state == 1, 0); bx += NP_BW[i] + 8; }
        st[0] = 0; scat(st, np_name[0] ? np_name : "Untitled"); if (np_dirty) scat(st, " *");
        text_r(F_UI, x + w, ay + 76, st, 0xAFC0C8, 240);
    }
    rrect(x, y, w, h, 10, 0x04080B, 215);
    if (!nplen) draw_text(F_UI, x + pad, y + pad + 22, "Start typing...", 0x6C7A84, 230);
    ls[0] = 0;
    for (i = 0; i < nplen; i++) {
        char s[2]; int cw_;
        if (npbuf[i] == '\n') { if (nl < 1490) ls[++nl] = i + 1; lx = 0; continue; }
        s[0] = npbuf[i]; s[1] = 0; cw_ = text_w(F_UI, s);
        if (lx + cw_ > maxw) { if (nl < 1490) ls[++nl] = i; lx = 0; }
        lx += cw_;
    }
    ls[nl + 1] = nplen + 1;
    ms = nl + 1 > vis ? nl + 1 - vis : 0;
    if (np_scroll > ms) np_scroll = ms;
    if (np_scroll < 0) np_scroll = 0;
    first = ms - np_scroll;
    for (ln = first; ln <= nl && ln < first + vis; ln++) {
        int a = ls[ln], b = (ln == nl) ? nplen : ls[ln + 1]; int yy = y + pad + 22 + (ln - first) * lh, tx;
        for (k = 0; a < b && k < 198; a++) if (npbuf[a] != '\n') tmp[k++] = npbuf[a];
        tmp[k] = 0;
        tx = draw_text(F_UI, x + pad, yy, tmp, 0xFFFFFF, 250);
        if (ln == nl && !np_scroll && !np_mode) fill_rect(tx + 1, yy - 18, 2, 24, ui_acc, 256);
    }
    if (ms) {                                        /* scroll bar */
        int th = h * vis / (nl + 1); if (th < 24) th = 24;
        rrect(x + w - 10, y + 8 + (h - 16 - th) * first / ms, 5, th, 3, 0xFFFFFF, 60);
    }
    u2s(n, (u32)nplen, 1); st[0] = 0; scat(st, n); scat(st, nplen == 1 ? " character" : " characters");
    draw_text(F_UI, x + 4, ay + AH - 14, st, 0x8E99A2, 230);
    if (np_msg[0]) text_c(F_UI, ax + AW / 2, ay + AH - 14, np_msg, 0xF2B84B, 245);
    text_r(F_UI, x + w, ay + AH - 14, "Ctrl+S save", 0x6C7A84, 220);
}

/* --------------------------------------------------------------- Explorer */
static u32 ex_dir = FS_ROOT, ex_stk[12];
static char ex_nm[12][28];
static int ex_dep, ex_n, ex_sel = -1, ex_top, ex_mode, ex_edn, ex_ready, ex_clk_i = -1, ex_clip_ok, ex_fresh;
static char ex_ed[32], ex_clip_nm[28];
static const char *ex_msg = "";
static u32 ex_clk_t, ex_clip_len;
static const char *EX_BL[7] = { "Up", "New folder", "New file", "Rename", "Delete", "Copy", "Paste" };
static const int   EX_BW[7] = { 60, 120, 100, 100, 90, 80, 80 };

static void ex_load(void) {
    ex_n = fs_state == 1 ? fs_list(ex_dir, EX_E, EX_MAXE) : 0;
    if (ex_n < 0) ex_n = 0;
    if (ex_sel >= ex_n) ex_sel = ex_n - 1;
    if (ex_top > ex_n - EX_ROWS) ex_top = ex_n - EX_ROWS;
    if (ex_top < 0) ex_top = 0;
}
static void ex_show(int i) { if (i < 0) return; if (i < ex_top) ex_top = i; if (i >= ex_top + EX_ROWS) ex_top = i - EX_ROWS + 1; }
static void ex_pick(const char *nm) { int i; for (i = 0; i < ex_n; i++) if (streq(EX_E[i].name, nm)) { ex_sel = i; ex_show(i); return; } }
static void ex_go(int d) {
    if (d < 0) d = 0;
    if (d > ex_dep) d = ex_dep;
    ex_dep = d; ex_dir = d > 0 ? ex_stk[d - 1] : FS_ROOT; ex_sel = -1; ex_top = 0; ex_msg = ""; ex_mode = 0; ex_load();
}
static int ex_open(int i) {                                             /* 1 = redraw, 2 = already redrawn */
    struct fs_ent_ *e; const char *err; int k;
    if (i < 0 || i >= ex_n) return 0;
    e = &EX_E[i];
    if (e->type == FS_DIR) {
        if (ex_dep >= 12) { ex_msg = "Folders are nested too deep"; return 1; }
        for (k = 0; k < 27 && e->name[k]; k++) ex_nm[ex_dep][k] = e->name[k];
        ex_nm[ex_dep][k] = 0;
        ex_stk[ex_dep] = e->ino; ex_dep++; ex_dir = e->ino; ex_sel = -1; ex_top = 0; ex_msg = ""; ex_load();
        return 1;
    }
    if (has_nxp(e->name)) {
        err = pt_load(e->ino, e->name, ex_dir);
        if (err) { ex_msg = err; return 1; }
        launch(6);
        return 2;
    }
    err = np_load(e->ino, e->name, ex_dir);
    if (err) { ex_msg = err; return 1; }
    launch(1);
    return 2;
}
static void ex_begin(int m) {
    ex_msg = "";
    if ((m == 3 || m == 4) && (ex_sel < 0 || ex_sel >= ex_n)) { ex_msg = "Select a file or folder first"; return; }
    ex_mode = m; ex_ed[0] = 0;
    scat(ex_ed, m == 1 ? "New folder" : m == 2 ? "New file.txt" : m == 3 ? EX_E[ex_sel].name : "");
    ex_edn = slen(ex_ed); ex_fresh = 1;
}
static void ex_commit(void) {
    int r = 0; char nm[32];
    ex_ed[ex_edn] = 0;
    if (ex_mode == 1) r = fs_create(ex_dir, ex_ed, FS_DIR);
    else if (ex_mode == 2) r = fs_create(ex_dir, ex_ed, FS_FILE);
    else if (ex_mode == 3) r = fs_rename(ex_dir, EX_E[ex_sel].name, ex_ed);
    else if (ex_mode == 4) { nm[0] = 0; scat(nm, EX_E[ex_sel].name); r = fs_remove(ex_dir, nm); if (np_ino && np_dir == ex_dir && streq(nm, np_name)) np_ino = 0; }
    if (r < 0) { ex_msg = fs_err(r); if (ex_mode == 4) ex_mode = 0; return; }
    nm[0] = 0; scat(nm, ex_ed);
    { int m = ex_mode; ex_mode = 0; ex_msg = m == 4 ? "Deleted" : ""; ex_load(); if (m != 4) ex_pick(nm); }
}
static void ex_edit_key(int c) {
    if (c == 27) { ex_mode = 0; ex_msg = ""; }
    else if (c == 10) ex_commit();
    else if (ex_mode == 4) { }
    else if (c == 8) { ex_fresh = 0; if (ex_edn) ex_ed[--ex_edn] = 0; }
    else if (c >= 32 && c < 127) { if (ex_fresh) { ex_edn = 0; ex_ed[0] = 0; } if (ex_edn < 27) { ex_ed[ex_edn++] = (char)c; ex_ed[ex_edn] = 0; } ex_fresh = 0; }
}
static void ex_copy(void) {
    struct fs_ent_ *e;
    if (ex_sel < 0 || ex_sel >= ex_n) { ex_msg = "Select a file first"; return; }
    e = &EX_E[ex_sel];
    if (e->type != FS_FILE) { ex_msg = "Only files can be copied"; return; }
    if (e->size > 65536u) { ex_msg = "File is too big to copy (max 64 KB)"; return; }
    { int n = fs_read(e->ino, EX_CLIP, 65536); if (n < 0) { ex_msg = "Disk error"; return; } ex_clip_len = (u32)n; }
    ex_clip_nm[0] = 0; scat(ex_clip_nm, e->name); ex_clip_ok = 1; ex_msg = "Copied";
}
static void ex_paste(void) {
    int k, r = 0; char c[48], n[12];
    if (!ex_clip_ok) { ex_msg = "Nothing to paste"; return; }
    for (k = 1; k < 30; k++) {
        c[0] = 0;
        if (k == 1) scat(c, "Copy of "); else { scat(c, "Copy "); u2s(n, (u32)k, 1); scat(c, n); scat(c, " of "); }
        scat(c, ex_clip_nm); c[27] = 0;
        r = fs_create(ex_dir, c, FS_FILE);
        if (r != FS_EEXIST) break;
    }
    if (r < 0) { ex_msg = fs_err(r); return; }
    { int w = fs_write_file((u32)r, EX_CLIP, ex_clip_len); if (w < 0) { fs_remove(ex_dir, c); ex_msg = fs_err(w); ex_load(); return; } }
    ex_msg = "Pasted"; ex_load(); ex_pick(c);
}
static int ex_key(int c) {                                              /* 0 nothing, 1 redraw, 2 already redrawn */
    if (fs_state != 1) return 0;
    if (c == 0x110) { if (ex_sel > 0) ex_sel--; else if (ex_sel < 0 && ex_n) ex_sel = 0; ex_show(ex_sel); return 1; }
    if (c == 0x111) { if (ex_sel < ex_n - 1) ex_sel++; ex_show(ex_sel); return 1; }
    if (c == 0x112) { ex_sel -= EX_ROWS; if (ex_sel < 0) ex_sel = ex_n ? 0 : -1; ex_show(ex_sel); return 1; }
    if (c == 0x113) { ex_sel += EX_ROWS; if (ex_sel > ex_n - 1) ex_sel = ex_n - 1; ex_show(ex_sel); return 1; }
    if (c == 8) { ex_go(ex_dep - 1); return 1; }
    if (c == 10) return ex_sel >= 0 ? ex_open(ex_sel) : 0;
    if (c == 0x114) { ex_begin(4); return 1; }
    if (c == 0x115) { ex_begin(3); return 1; }
    if (c == CTRL('c')) { ex_copy(); return 1; }
    if (c == CTRL('v')) { ex_paste(); return 1; }
    return 0;
}
static const char *ex_seg(int k) { return k == 0 ? "Home" : ex_nm[k - 1]; }
static void ex_crumb_pos(int k, int *cx, int *cw) {
    int i, x = 16 + 14 + text_w(F_UI, "This PC  >  ");
    for (i = 0; i < k; i++) x += text_w(F_UI, ex_seg(i)) + text_w(F_UI, "  >  ");
    *cx = x; *cw = text_w(F_UI, ex_seg(k));
}
static int ex_btn_on(int i) {
    switch (i) {
    case 0: return ex_dep > 0;
    case 3: case 4: return ex_sel >= 0;
    case 5: return ex_sel >= 0 && ex_sel < ex_n && EX_E[ex_sel].type == FS_FILE;
    case 6: return ex_clip_ok;
    }
    return 1;
}
static int ex_click(int rx, int ry) {                                   /* 1 = redraw, 2 = already redrawn */
    int i, bx = 16;
    if (fs_state != 1) return 1;
    if (ry >= 130 && ry < 164 && ex_mode) {
        if (inrect(rx, ry, AW - 106, 130, 90, 34)) { ex_mode = 0; ex_msg = ""; }
        else if (inrect(rx, ry, AW - 204, 130, 90, 34)) ex_commit();
        return 1;
    }
    if (ex_mode) return 1;
    if (ry >= 52 && ry < 86) {
        for (i = 0; i < 7; i++) {
            if (rx >= bx && rx < bx + EX_BW[i]) {
                if (!ex_btn_on(i)) { ex_msg = i == 6 ? "Nothing to paste" : i == 0 ? "" : "Select a file or folder first"; break; }
                ex_msg = "";
                if (i == 0) ex_go(ex_dep - 1); else if (i == 1) ex_begin(1); else if (i == 2) ex_begin(2); else if (i == 3) ex_begin(3);
                else if (i == 4) ex_begin(4); else if (i == 5) ex_copy(); else ex_paste();
                break;
            }
            bx += EX_BW[i] + 8;
        }
        return 1;
    }
    if (ry >= 94 && ry < 128) {
        for (i = 0; i < ex_dep; i++) { int cx, cw; ex_crumb_pos(i, &cx, &cw); if (rx >= cx - 6 && rx < cx + cw + 6) { ex_go(i); return 1; } }
        return 1;
    }
    if (ry >= EX_RY0 && ry < EX_RY0 + EX_ROWS * EX_RH) {
        if (rx >= AW - 34) { if (ry < EX_RY0 + EX_ROWS * EX_RH / 2) ex_top -= EX_ROWS; else ex_top += EX_ROWS; if (ex_top > ex_n - EX_ROWS) ex_top = ex_n - EX_ROWS; if (ex_top < 0) ex_top = 0; return 1; }
        i = ex_top + (ry - EX_RY0) / EX_RH;
        if (i < ex_n) {
            u32 now = ms_now();
            if (i == ex_clk_i && now - ex_clk_t < EX_DBL) { ex_clk_i = -1; return ex_open(i); }
            ex_sel = i; ex_clk_i = i; ex_clk_t = now; ex_msg = "";
        } else { ex_sel = -1; ex_clk_i = -1; }
    }
    return 1;
}
static void app_explorer(void) {
    int i, bx, x = ax + 16, cw = AW - 32;
    char b[40], n[12];
    if (fs_state != 1) {
        text_c(F_BIG, ax + AW / 2, ay + 250, fs_state < 0 ? "This is not a Nexora data disk" : "No data disk found", 0xFFFFFF, 245);
        text_c(F_UI, ax + AW / 2, ay + 300, fs_state < 0 ? "The second disk holds something else, so it was left untouched." : "Start Nexora with  make run  and a data disk is created for you.", 0xAFC0C8, 235);
        return;
    }
    if (!ex_ready) { ex_ready = 1; ex_load(); }
    bx = x;
    for (i = 0; i < 7; i++) { fs_btn(bx, ay + 52, EX_BW[i], EX_BL[i], ex_btn_on(i) && !ex_mode, i == 4 && ex_btn_on(i) && !ex_mode ? 0xC8454D : 0); bx += EX_BW[i] + 8; }
    rrect(x, ay + 94, cw, 34, 8, 0xFFFFFF, 14);
    draw_text(F_UI, x + 14, ay + 118, "This PC  >  ", 0x8E99A2, 240);
    for (i = 0; i <= ex_dep; i++) {
        int cx, cwid; ex_crumb_pos(i, &cx, &cwid);
        draw_text(F_UI, ax + cx, ay + 118, ex_seg(i), i == ex_dep ? 0xFFFFFF : 0xAFC0C8, 250);
        if (i < ex_dep) draw_text(F_UI, ax + cx + cwid, ay + 118, "  >  ", 0x8E99A2, 240);
    }
    if (ex_mode) {
        rrect(x, ay + 130, cw, 34, 8, ex_mode == 4 ? 0xC8454D : ui_acc, 45);
        if (ex_mode == 4) {
            b[0] = 0; scat(b, "Delete \""); scat(b, EX_E[ex_sel].name); scat(b, "\" for good?");
            text_fit(F_UI, x + 14, ay + 154, b, cw - 220, 0xFFFFFF, 250);
            fs_btn(ax + AW - 204, ay + 130, 90, "Delete", 1, 0xC8454D);
        } else {
            draw_text(F_UI, x + 14, ay + 154, ex_mode == 1 ? "Folder name:" : ex_mode == 2 ? "File name:" : "Rename to:", 0xDDE6EA, 245);
            rrect(x + 176, ay + 133, cw - 176 - 210, 28, 6, 0x04080B, 230);
            { int tx = draw_text(F_UI, x + 186, ay + 154, ex_ed, 0xFFFFFF, 250); fill_rect(tx + 1, ay + 137, 2, 20, ui_acc, 256); }
            fs_btn(ax + AW - 204, ay + 130, 90, "OK", 1, 0);
        }
        fs_btn(ax + AW - 106, ay + 130, 90, "Cancel", 1, 0);
    } else {
        draw_text(F_UI, x + 62, ay + 154, "Name", 0x8E99A2, 235); draw_text(F_UI, x + 430, ay + 154, "Type", 0x8E99A2, 235);
        text_r(F_UI, x + 600, ay + 154, "Size", 0x8E99A2, 235); draw_text(F_UI, x + 635, ay + 154, "Modified", 0x8E99A2, 235);
    }
    for (i = 0; i < EX_ROWS && ex_top + i < ex_n; i++) {
        struct fs_ent_ *e = &EX_E[ex_top + i]; int ry = ay + EX_RY0 + i * EX_RH, sel = ex_top + i == ex_sel, isd = e->type == FS_DIR;
        if (sel) rrect(x, ry, cw - 12, EX_RH - 4, 8, ui_acc, 75); else if (i & 1) rrect(x, ry, cw - 12, EX_RH - 4, 8, 0xFFFFFF, 6);
        if (isd) { rrect(x + 16, ry + 6, 14, 8, 3, 0xF2B84B, 256); rrect(x + 16, ry + 10, 28, 18, 5, 0xFFD36E, 256); }
        else { rrect(x + 21, ry + 4, 20, 26, 4, 0xDCE6EC, 245); fill_rect(x + 25, ry + 12, 12, 2, 0x8E99A2, 200); fill_rect(x + 25, ry + 18, 12, 2, 0x8E99A2, 200); fill_rect(x + 25, ry + 24, 8, 2, 0x8E99A2, 200); }
        text_fit(F_UI, x + 62, ry + 25, e->name, 350, 0xFFFFFF, 250);
        draw_text(F_UI, x + 430, ry + 25, isd ? "Folder" : "File", 0xAFC0C8, 240);
        if (!isd) { fmt_size(b, e->size); text_r(F_UI, x + 600, ry + 25, b, 0xAFC0C8, 240); }
        fmt_date(b, e->mtime); draw_text(F_UI, x + 635, ry + 25, b, 0xAFC0C8, 235);
    }
    if (!ex_n) text_c(F_UI, ax + AW / 2, ay + EX_RY0 + 120, "This folder is empty", 0x6C7A84, 235);
    if (ex_n > EX_ROWS) {
        int th = EX_ROWS * EX_RH * EX_ROWS / ex_n, tr = EX_ROWS * EX_RH - 8 - th;
        rrect(x + cw - 8, ay + EX_RY0 + 4 + tr * ex_top / (ex_n - EX_ROWS), 5, th, 3, 0xFFFFFF, 70);
    }
    u2s(n, (u32)ex_n, 1); b[0] = 0; scat(b, n); scat(b, ex_n == 1 ? " item   |   " : " items   |   ");
    { char f[24]; fmt_size(f, fs_free_bytes()); scat(b, f); scat(b, " free of "); fmt_size(f, fs_total_bytes()); scat(b, f); }
    draw_text(F_UI, x + 4, ay + AH - 14, b, 0x8E99A2, 230);
    if (ex_msg[0]) text_r(F_UI, x + cw, ay + AH - 14, ex_msg, 0xF2B84B, 245);
}
static void app_terminal(void) {
    int x = ax + 16, y = ay + 56, w = AW - 32, h = AH - 72, i, tx; char p[100];
    rrect(x, y, w, h, 10, 0x03070A, 240);
    for (i = 0; i < tln; i++) draw_text(F_UI, x + 16, y + 34 + i * 29, tl[i], starts(tl[i], "nexora>") ? 0x7CF29C : 0xDDE6EA, 245);
    tx = draw_text(F_UI, x + 16, y + 34 + tln * 29, "nexora> ", 0x7CF29C, 250);
    p[0] = 0; scat(p, tin);
    tx = draw_text(F_UI, tx, y + 34 + tln * 29, p, 0xFFFFFF, 250);
    fill_rect(tx + 2, y + 34 + tln * 29 - 18, 11, 3 + 20, 0xFFFFFF, 200);
}
static void app_calc(void) {
    int gx = ax + (AW - (4 * CBW + 3 * CBG)) / 2, gy = ay + 150, r, c; char ds[16];
    rrect(gx, ay + 60, 4 * CBW + 3 * CBG, 76, 14, 0x04080B, 225);
    if (cerr) { ds[0] = 0; scat(ds, "Error"); } else itoa_s(ds, cval);
    text_r(F_BIG, gx + 4 * CBW + 3 * CBG - 22, ay + 112, ds, cerr ? 0xFF8A80 : 0xFFFFFF, 256);
    if (cop && !cerr) { char o[2]; o[0] = (char)cop; o[1] = 0; draw_text(F_UI, gx + 20, ay + 90, o, ui_acc, 256); }
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++) {
            int bx = gx + c * (CBW + CBG), by = gy + r * (CBH + CBG), k = CB[r][c];
            int isop = (k == '/' || k == '*' || k == '-' || k == '+'), hit = inrect(mx, my, bx, by, CBW, CBH);
            char lab[2]; lab[0] = (char)k; lab[1] = 0;
            if (k == '=') rrect(bx, by, CBW, CBH, 14, ui_acc, hit ? 256 : 225);
            else if (k == 'C') rrect(bx, by, CBW, CBH, 14, 0xFF6F61, hit ? 210 : 150);
            else if (isop) rrect(bx, by, CBW, CBH, 14, ui_acc, hit ? 130 : 80);
            else rrect(bx, by, CBW, CBH, 14, 0xFFFFFF, hit ? 56 : 28);
            text_c(F_BIG, bx + CBW / 2, by + CBH / 2 + 12, lab, k == '=' ? 0x06141A : 0xFFFFFF, 256);
        }
}
static void dyn_redraw(void);
static void refresh_all(void);
/* ---- power, time ---- */
static void power_screen(const char *msg) {
    memcpy(SCR, BACK, (unsigned)W * H * 4);
    cv = BACK; fill_rect(0, 0, W, H, 0x000000, 256);
    text_c(F_BIG, W / 2, H / 2 + 12, msg, 0xFFFFFF, 240);
    crossfade(400);
}
static void power_restart(void) {
    if (st_dirty) { st_dirty = 0; settings_save(); }
    power_screen("Restarting...");
#ifndef HOST
    { int g; for (g = 0; g < 100000 && (inb(0x64) & 2); g++) { } outb(0x64, 0xFE); }     /* keyboard controller reset */
    for (;;) __asm__ volatile("hlt");
#else
    for (;;) plat_wait(100);
#endif
}
static void power_off(void) {
    if (st_dirty) { st_dirty = 0; settings_save(); }
    power_screen("Shutting down...");
#ifndef HOST
    outw(0x604, 0x2000); outw(0xB004, 0x2000); outw(0x4004, 0x3400);                   /* QEMU / Bochs / VirtualBox power off */
    cv = BACK; fill_rect(0, 0, W, H, 0x000000, 256);
    text_c(F_UI, W / 2, H / 2, "It is now safe to turn off your computer.", 0xAEB8BE, 240);
    present(0, 0, W, H);
    for (;;) __asm__ volatile("cli; hlt");
#else
    for (;;) plat_wait(100);
#endif
}
static u8 bcd(u8 v) { return (u8)(((v / 10) << 4) | (v % 10)); }
static void rtc_write(int y, int mo, int d, int h, int m) {   /* raw clock values (time zone already taken out) */
#ifndef HOST
    u8 b = cmos(0x0B), hh = (u8)h, mm = (u8)m, dd = (u8)d, mon = (u8)mo, yy = (u8)(y % 100);
    outb(0x70, 0x0B); outb(0x71, (u8)(b | 0x80));  /* freeze the clock while writing */
    if (!(b & 2)) { u8 pm = hh >= 12 ? 0x80 : 0; hh = (u8)(hh % 12 ? hh % 12 : 12); if (!(b & 4)) hh = bcd(hh); hh |= pm; }
    else if (!(b & 4)) hh = bcd(hh);
    if (!(b & 4)) { mm = bcd(mm); dd = bcd(dd); mon = bcd(mon); yy = bcd(yy); }
    outb(0x70, 4); outb(0x71, hh); outb(0x70, 2); outb(0x71, mm);
    outb(0x70, 7); outb(0x71, dd); outb(0x70, 8); outb(0x71, mon); outb(0x70, 9); outb(0x71, yy);
    outb(0x70, 0x0B); outb(0x71, (u8)(b & ~0x80));
#else
    host_rtc_set(y, mo, d, h, m);
#endif
}
static void rtc_set_local(int y, int mo, int d, int h, int m) {   /* what the clock should SHOW now (time zone included) */
    int mins = h * 60 + m - TZS[tz_idx].m;
    while (mins < 0)     { mins += 1440; if (--d < 1) { if (--mo < 1) { mo = 12; y--; } d = dim(y, mo); } }
    while (mins >= 1440) { mins -= 1440; if (++d > dim(y, mo)) { d = 1; if (++mo > 12) { mo = 1; y++; } } }
    rtc_write(y, mo, d, mins / 60, mins % 60);
}
static void settings_reset(void) {
    int i; const char *dn = "Nexora User", *dp = "11223344";
    mspeed = 3; glass_lvl = 2; show_w = 1; clock24 = 0; cur_level = 3; accent = 0; anim_lvl = 2; accel_on = 1; show_names = 1; autolock_lvl = 0;
    tz_idx = 3; kb_rate = 1; kb_delay = 1; win_theme = 0; win_glass = 0; autooff_lvl = 0; kbd_apply();
    for (i = 0; dn[i]; i++) uname[i] = dn[i];
    uname[i] = 0;
    for (i = 0; dp[i]; i++) upass[i] = dp[i];
    upass[i] = 0;
    night_finish(); wp_choice = 0; WALL = WALL_N; set_msg = ""; set_edit = 0; st_dirty = 1;
    cursor_resize(); refresh_all();
}
static void loading_toast(const char *t) {
    int w = 380, h = 80, x = (W - w) / 2, y = (H - h) / 2;
    cv = BACK; rrect(x, y, w, h, 20, 0x000000, 210);
    text_c(F_UI, W / 2, y + 49, t, 0xFFFFFF, 250);
    present(x, y, w, h);
}

/* ======================================================================
 *  SETTINGS APP  (Windows style: search + sidebar + 10 pages)
 *  Every control registers its own click area while it is drawn (hit()),
 *  so the drawing and the clicking can never drift apart.
 * ====================================================================== */
#define NPG 10
#define CX0 264                                   /* content area, relative to the window */
#define CW  720
#define SX(v) (ax + (v))
#define SY(v) (ay + (v))
enum { H_NONE, H_PAGE, H_GOTO, H_SEARCH, H_SRES, H_T24, H_TWID, H_TNAMES, H_TGLASSW, H_TACCEL, H_WALL, H_ACC, H_THEME, H_ANIM,
       H_MSL, H_CSL, H_KRATE, H_KDELAY, H_TEST, H_TZ, H_DAY, H_MON, H_YEAR, H_HOUR, H_MIN, H_NAME, H_NAMEB, H_PASS, H_PASSB,
       H_ALOCK, H_AOFF, H_LOCK, H_RESTART, H_OFF, H_RESET };
struct hit_ { short x, y, w, h, id, a; };
#define MAXHIT 200
static struct hit_ hits[MAXHIT];
static int nhit;
static void hit(int rx, int ry, int w, int h, int id, int a) {
    if (nhit < MAXHIT) { hits[nhit].x = (short)rx; hits[nhit].y = (short)ry; hits[nhit].w = (short)w; hits[nhit].h = (short)h; hits[nhit].id = (short)id; hits[nhit].a = (short)a; nhit++; }
}
static const char *const PGN[NPG] = { "Home", "System", "Network", "Personalization", "Devices", "Time & date", "Accounts", "Storage", "Power & lock", "About" };
static const u32 PGC[NPG] = { 0xFFB347, 0x4FA3FF, 0x3DD6C6, 0xFF7AA8, 0x9B8CFF, 0x58D68D, 0x5DADE2, 0xF5B041, 0xEC7063, 0xA9B7C0 };
struct srch_ { const char *n; unsigned char pg; };
static const struct srch_ SRCH[] = {
    { "Wallpaper", 3 }, { "Accent color", 3 }, { "Window style", 3 }, { "Glass windows", 3 }, { "Show widgets", 3 }, { "App names", 3 },
    { "Resolution", 1 }, { "Display", 1 }, { "Animations", 1 }, { "Performance", 1 },
    { "Wi-Fi", 2 }, { "Bluetooth", 2 }, { "Ethernet", 2 }, { "Network adapter", 2 },
    { "Mouse speed", 4 }, { "Cursor size", 4 }, { "Pointer acceleration", 4 }, { "Keyboard repeat", 4 }, { "Keyboard test", 4 },
    { "Time zone", 5 }, { "Set date", 5 }, { "Set time", 5 }, { "24-hour clock", 5 },
    { "Display name", 6 }, { "Password", 6 }, { "Account", 6 },
    { "Storage", 7 }, { "Disk space", 7 },
    { "Auto-lock", 8 }, { "Auto shut down", 8 }, { "Lock screen", 8 }, { "Restart", 8 }, { "Shut down", 8 }, { "Power", 8 },
    { "About", 9 }, { "Version", 9 }, { "Reset settings", 9 }
};
#define NSRCH ((int)(sizeof(SRCH) / sizeof(SRCH[0])))
static int ci_has(const char *hay, const char *nd) {
    int i, k;
    if (!nd[0]) return 0;
    for (i = 0; hay[i]; i++) { k = 0; while (nd[k] && hay[i + k] && lc(hay[i + k]) == lc(nd[k])) k++; if (!nd[k]) return 1; }
    return 0;
}
static int srch_find(int *out, int max) {         /* settings whose name contains what was typed */
    int i, n = 0;
    for (i = 0; i < NSRCH && n < max; i++) if (ci_has(SRCH[i].n, edbuf) || ci_has(PGN[SRCH[i].pg], edbuf)) out[n++] = i;
    return n;
}

/* ---- small drawing helpers (absolute screen coordinates) ---- */
static u32 th_bg(void) { return THB[win_theme]; }
static void set_toggle(int x, int y, int on) {
    rrect(x, y, 52, 28, 14, on ? ui_acc : 0x3A4650, 256);
    disc(x + (on ? 38 : 14), y + 14, 10, 0, 0xFFFFFF, 0xFFFFFF, 256);
}
static void set_slider(int x, int y, int w, int v, const char *lo, const char *hi) {
    int i, kx = x + v * w / 4;
    rrect(x, y, w, 8, 4, 0xFFFFFF, 55);
    rrect(x, y, kx - x + 2, 8, 4, ui_acc, 256);
    for (i = 0; i < 5; i++) fill_rect(x + i * w / 4 - 1, y + 14, 2, 8, 0xFFFFFF, 90);
    disc(kx, y + 4, 15, 0, 0xFFFFFF, 0xFFFFFF, 256);
    disc(kx, y + 4, 9, 0, ui_acc, ui_acc, 256);
    draw_text(F_UI, x - 2, y + 46, lo, 0x8E99A2, 230);
    text_r(F_UI, x + w + 2, y + 46, hi, 0x8E99A2, 230);
}
static void set_chip(int x, int y, int w, int h, const char *t, int on) {
    rrect(x, y, w, h, h / 2, ui_acc, on ? 256 : 70);
    if (!on) rrect(x + 1, y + 1, w - 2, h - 2, h / 2 - 1, th_bg(), 235);
    text_c(F_UI, x + w / 2, y + h / 2 + 8, t, on ? 0x06141A : 0xFFFFFF, 250);
}
static void set_field(int x, int y, int w, int h, int editing) {
    rrect(x, y, w, h, 14, editing ? ui_acc : 0xFFFFFF, editing ? 230 : 60);
    rrect(x + 1, y + 1, w - 2, h - 2, 13, mix(th_bg(), 0x000000, 70), 235);
}
static void draw_cursor_sample(int x, int y) {          /* the real pointer, at the size currently chosen */
    int i, j;
    if (!cur_ready) cursor_build();
    for (j = 0; j < CUR_H; j++) for (i = 0; i < CUR_W; i++) {
        u32 a = cur_a[j * CUR_W + i];
        if (a && x + i < W && y + j < H) { u32 *p = &BACK[(y + j) * W + x + i]; *p = mix(*p, cur_g[j * CUR_W + i] * 0x010101u, a > 256 ? 256 : a); }
    }
}
static void st_card(int x, int y, int w, int h) { rrect(x, y, w, h, 14, 0xFFFFFF, 20); }
static void st_sep(int x, int y, int w) { fill_rect(x + 16, y, w - 32, 1, 0xFFFFFF, 24); }
static void st_head(int x, int y, const char *t) { draw_text(F_UI, x, y, t, 0xAEB8BE, 235); }
static void st_chev(int x, int y) { line(x, y - 8, x + 8, y, 2, 0xAEB8BE, 230); line(x + 8, y, x, y + 8, 2, 0xAEB8BE, 230); }
/* a 52 px row inside a card: label on the left, value on the right, optional arrow */
static void st_row(int x, int y, int w, const char *t, const char *v, u32 vc, int chev) {
    int lw = text_w(F_UI, t), right = x + w - (chev ? 52 : 20), maxw = right - (x + 18 + lw + 24);
    draw_text(F_UI, x + 18, y + 33, t, 0xFFFFFF, 245);
    if (v) { if (text_w(F_UI, v) <= maxw) text_r(F_UI, right, y + 33, v, vc, 238); else text_fit(F_UI, x + 18 + lw + 24, y + 33, v, maxw, vc, 238); }
    if (chev) st_chev(x + w - 30, y + 26);
}
static void st_toggle(int rx, int ry, int on, int id) { set_toggle(SX(rx), SY(ry), on); hit(rx - 6, ry - 6, 64, 40, id, 0); }
static void st_chips(int rx, int ry, int w, int h, int gap, const char *const *nm, int n, int sel, int id) {
    int i;
    for (i = 0; i < n; i++) { set_chip(SX(rx + i * (w + gap)), SY(ry), w, h, nm[i], sel == i); hit(rx + i * (w + gap), ry, w, h, id, i); }
}
static void st_btn(int rx, int ry, int w, int h, const char *t, int on, int id, int a) { set_chip(SX(rx), SY(ry), w, h, t, on); hit(rx, ry, w, h, id, a); }
/* [-] value [+] */
static void st_step(int rx, int ry, int lw, const char *lab, const char *val, int id) {
    draw_text(F_UI, SX(rx), SY(ry + 27), lab, 0xFFFFFF, 245);
    set_chip(SX(rx + lw), SY(ry), 44, 38, "-", 0); hit(rx + lw, ry, 44, 38, id, -1);
    text_c(F_UI, SX(rx + lw + 44 + 34), SY(ry + 27), val, ui_acc, 250);
    set_chip(SX(rx + lw + 112), SY(ry), 44, 38, "+", 0); hit(rx + lw + 112, ry, 44, 38, id, 1);
}
static void st_thumb(int x, int y, int i) {
    int xx, yy;
    if ((i == 0 && bw_night < H) || (i == 1 && bw_dune < H)) fill_rect(x, y, TW_, TH_, 0x1B1D23, 256);     /* preview not built yet */
    else for (yy = 0; yy < TH_; yy++) for (xx = 0; xx < TW_; xx++) BACK[(y + yy) * W + x + xx] = THUMBS[i * TW_ * TH_ + yy * TW_ + xx];
}
static void st_title(const char *t) { draw_text(F_BIG, SX(CX0), SY(150), t, 0xFFFFFF, 250); }
static void pg_icon(int i, int cx, int cy) {
    u32 w = 0xFFFFFF, c = PGC[i];
    rrect(cx - 16, cy - 16, 32, 32, 9, c, 256);
    switch (i) {
    case 0: line(cx - 9, cy + 1, cx, cy - 8, 2, w, 256); line(cx, cy - 8, cx + 9, cy + 1, 2, w, 256); rrect(cx - 6, cy + 1, 12, 9, 2, w, 256); break;
    case 1: rrect(cx - 10, cy - 9, 20, 14, 3, w, 256); rrect(cx - 8, cy - 7, 16, 10, 2, c, 256); fill_rect(cx - 5, cy + 8, 10, 2, w, 256); break;
    case 2: fill_rect(cx - 9, cy + 2, 5, 7, w, 256); fill_rect(cx - 2, cy - 3, 5, 12, w, 256); fill_rect(cx + 5, cy - 8, 5, 17, w, 256); break;
    case 3: disc(cx, cy, 10, 0, w, w, 256); disc(cx - 4, cy - 3, 2, 0, c, c, 256); disc(cx + 4, cy - 3, 2, 0, c, c, 256); disc(cx, cy + 4, 2, 0, c, c, 256); break;
    case 4: rrect(cx - 7, cy - 10, 14, 20, 7, w, 256); fill_rect(cx - 1, cy - 10, 2, 8, c, 256); break;
    case 5: disc(cx, cy, 11, 8, w, w, 256); line(cx, cy, cx, cy - 6, 2, w, 256); line(cx, cy, cx + 5, cy + 2, 2, w, 256); break;
    case 6: disc(cx, cy - 4, 5, 0, w, w, 256); rrect(cx - 9, cy + 3, 18, 9, 4, w, 256); break;
    case 7: rrect(cx - 10, cy - 10, 20, 6, 2, w, 256); rrect(cx - 10, cy - 3, 20, 6, 2, w, 256); rrect(cx - 10, cy + 4, 20, 6, 2, w, 256); break;
    case 8: disc(cx, cy + 1, 10, 7, w, w, 256); line(cx, cy - 11, cx, cy, 2, w, 256); break;
    default: disc(cx, cy, 11, 8, w, w, 256); fill_rect(cx - 1, cy - 1, 3, 8, w, 256); fill_rect(cx - 1, cy - 7, 3, 3, w, 256); break;
    }
}
static void mspeed_str(char *v) { char n[12]; u2s(n, (u32)MSP[mspeed] * 5 / 10, 1); v[0] = 0; scat(v, n); scat(v, "."); u2s(n, (u32)MSP[mspeed] * 5 % 10, 1); scat(v, n); scat(v, "x"); }
static const char *const AL_N[5] = { "Off", "1 min", "5 min", "10 min", "30 min" };
static const char *const AO_N[5] = { "Never", "15 min", "30 min", "1 hour", "2 hours" };
static const char *const AN_N[4] = { "Off", "Fast", "Normal", "Slow" };
static void acc_name(char *hs, const char **acc, u32 *col) {
    hyper_sig(hs);
    *acc = starts(hs, "KVMK") ? "KVM (hardware speed)" : starts(hs, "TCGT") ? "TCG (slow software mode)" : starts(hs, "none") ? "unknown" : hs;
    *col = starts(hs, "TCGT") ? 0xFF8A80 : 0x7CF29C;
}
static void hex4(char *o, u32 v) { static const char HX[] = "0123456789ABCDEF"; o[0] = HX[(v >> 12) & 15]; o[1] = HX[(v >> 8) & 15]; o[2] = HX[(v >> 4) & 15]; o[3] = HX[v & 15]; o[4] = 0; }
static void fmt_mb(char *o, u32 bytes) { char n[12]; u32 t = (bytes >> 10) * 10u >> 10; u2s(n, t / 10, 1); o[0] = 0; scat(o, n); scat(o, "."); u2s(n, t % 10, 1); scat(o, n); scat(o, " MB"); }

/* ---- page: Home ---- */
static void pg_home(void) {
    struct tm_ t; char ts[16], ap[4], ds[40], cpu[64], v[20]; int x = CX0, y = 170, i;
    rtc_time(&t); time_str(&t, ts, ap); date_str(&t, ds); cpu_brand(cpu);
    if (ap[0]) { scat(ts, " "); scat(ts, ap); }
    st_card(SX(x), SY(y), CW, 96);
    draw_logo(SX(x + 22), SY(y + 17), 52, 61, 256);
    draw_text(F_BIG, SX(x + 96), SY(y + 46), "Nexora OS", 0xFFFFFF, 250);
    text_fit(F_UI, SX(x + 96), SY(y + 78), cpu, 340, 0xAEB8BE, 235);
    text_r(F_BIG, SX(x + CW - 22), SY(y + 46), ts, ui_acc, 250);
    text_r(F_UI, SX(x + CW - 22), SY(y + 78), ds, 0xAEB8BE, 235);
    y = 286;
    st_card(SX(x), SY(y), 352, 204);
    st_head(SX(x + 18), SY(y + 32), "Recommended settings");
    mspeed_str(v);
    st_row(SX(x), SY(y + 48), 352, "Wi-Fi", "No driver yet", 0xAEB8BE, 1); hit(x, y + 48, 352, 52, H_GOTO, 2);
    st_sep(SX(x), SY(y + 100), 352);
    st_row(SX(x), SY(y + 100), 352, "Mouse", v, ui_acc, 1); hit(x, y + 100, 352, 52, H_GOTO, 4);
    st_sep(SX(x), SY(y + 152), 352);
    st_row(SX(x), SY(y + 152), 352, "Lock screen", AL_N[autolock_lvl], ui_acc, 1); hit(x, y + 152, 352, 52, H_GOTO, 8);
    st_card(SX(x + 368), SY(y), 352, 204);
    st_head(SX(x + 386), SY(y + 32), "Quick settings");
    draw_text(F_UI, SX(x + 386), SY(y + 81), "24-hour clock", 0xFFFFFF, 245); st_toggle(x + 368 + 352 - 70, y + 58, clock24, H_T24);
    draw_text(F_UI, SX(x + 386), SY(y + 133), "Show widgets", 0xFFFFFF, 245);  st_toggle(x + 368 + 352 - 70, y + 110, show_w, H_TWID);
    draw_text(F_UI, SX(x + 386), SY(y + 185), "App names", 0xFFFFFF, 245);     st_toggle(x + 368 + 352 - 70, y + 162, show_names, H_TNAMES);
    y = 510;
    st_card(SX(x), SY(y), CW, 130);
    st_thumb(SX(x + 22), SY(y + 29), wp_choice);
    st_head(SX(x + 176), SY(y + 40), "Wallpaper");
    draw_text(F_UI, SX(x + 176), SY(y + 68), wp_name(wp_choice), 0xFFFFFF, 245);
    for (i = 0; i < 6; i++) { int cx = x + 190 + i * 40, cy = y + 98; disc(SX(cx), SY(cy), 13, 0, ACC1[i], ACC1[i], 256); if (i == accent) disc(SX(cx), SY(cy), 17, 14, 0xFFFFFF, 0xFFFFFF, 256); hit(cx - 18, cy - 18, 36, 36, H_ACC, i); }
    st_btn(x + CW - 212, y + 41, 190, 48, "Personalize", 0, H_GOTO, 3);
}

/* ---- page: System ---- */
static void pg_system(void) {
    char r[40], n[12], hs[16], cpu[64], up[20]; const char *acc; u32 acol; int x = CX0, y = 170;
    st_card(SX(x), SY(y), CW, 156);
    u2s(n, (u32)W, 1); r[0] = 0; scat(r, n); scat(r, " x "); u2s(n, (u32)H, 1); scat(r, n);
    st_row(SX(x), SY(y), CW, "Resolution", r, 0xFFFFFF, 0); st_sep(SX(x), SY(y + 52), CW);
    st_row(SX(x), SY(y + 52), CW, "Color depth", "32-bit", 0xFFFFFF, 0); st_sep(SX(x), SY(y + 104), CW);
    st_row(SX(x), SY(y + 104), CW, "Wallpaper", wp_name(wp_choice), ui_acc, 0);
    y = 346;
    st_card(SX(x), SY(y), CW, 120);
    draw_text(F_UI, SX(x + 18), SY(y + 33), "Animation speed", 0xFFFFFF, 245);
    st_chips(x + 18, y + 56, 160, 42, 16, AN_N, 4, anim_lvl, H_ANIM);
    y = 486;
    acc_name(hs, &acc, &acol); cpu_brand(cpu);
    u2s(n, ms_now() / 60000u, 1); up[0] = 0; scat(up, n); scat(up, " min");
    st_card(SX(x), SY(y), CW, 156);
    st_row(SX(x), SY(y), CW, "Running on", acc, acol, 0); st_sep(SX(x), SY(y + 52), CW);
    st_row(SX(x), SY(y + 52), CW, "Processor", cpu, 0xFFFFFF, 0); st_sep(SX(x), SY(y + 104), CW);
    st_row(SX(x), SY(y + 104), CW, "Uptime", up, 0xFFFFFF, 0);
}

/* ---- page: Network & internet (honest status: there is no network driver yet) ---- */
static int net_done, net_ok; static u32 net_vid, net_did;
static void pg_net(void) {
    char id[12], nm[48]; const char *dn; int x = CX0, y = 170;
    if (!net_done) { net_done = 1; net_ok = pci_net(&net_vid, &net_did); }
    st_card(SX(x), SY(y), CW, 156);
    st_row(SX(x), SY(y), CW, "Wi-Fi", "No driver yet", 0xFFB86B, 0); st_sep(SX(x), SY(y + 52), CW);
    st_row(SX(x), SY(y + 52), CW, "Ethernet", net_ok ? "Adapter found, no driver yet" : "No adapter found", 0xFFB86B, 0); st_sep(SX(x), SY(y + 104), CW);
    st_row(SX(x), SY(y + 104), CW, "Bluetooth", "No driver yet", 0xFFB86B, 0);
    y = 372;
    st_head(SX(x), SY(y), "Network adapter (PCI scan)");
    y += 14;
    st_card(SX(x), SY(y), CW, 156);
    dn = "Unknown adapter";
    if (net_ok) {
        if (net_vid == 0x8086 && net_did == 0x100E) dn = "Intel 82540EM (e1000)";
        else if (net_vid == 0x8086 && net_did == 0x10D3) dn = "Intel 82574L (e1000e)";
        else if (net_vid == 0x10EC && net_did == 0x8139) dn = "Realtek RTL8139";
        else if (net_vid == 0x1AF4) dn = "Virtio network";
        hex4(id, net_vid); id[4] = ':'; hex4(id + 5, net_did);
    } else { dn = "none"; id[0] = '-'; id[1] = 0; }
    nm[0] = 0; scat(nm, dn);
    st_row(SX(x), SY(y), CW, "Adapter", nm, 0xFFFFFF, 0); st_sep(SX(x), SY(y + 52), CW);
    st_row(SX(x), SY(y + 52), CW, "PCI ID", id, 0xFFFFFF, 0); st_sep(SX(x), SY(y + 104), CW);
    st_row(SX(x), SY(y + 104), CW, "IP address", "not connected", 0xAEB8BE, 0);
    draw_text(F_UI, SX(x), SY(y + 196), "Internet needs a network driver. That is the next big project.", 0x8E99A2, 225);
}

/* ---- page: Personalization ---- */
static const char *const WS_N[4] = { "Midnight", "Graphite", "Ink blue", "Plum" };
static void pg_pers(void) {
    int total = 2 + nwp, i, x = CX0;
    draw_text(F_UI, SX(x), SY(188), "Wallpaper", 0xFFFFFF, 250);
    text_r(F_UI, SX(x + CW), SY(188), wp_name(wp_choice), ui_acc, 250);
    for (i = 0; i < total; i++) {
        int tx = x + (i % 5) * 143 + 3, ty = 204 + (i / 5) * 88;
        rrect(SX(tx - 3), SY(ty - 3), 134, 78, 9, i == wp_choice ? ui_acc : 0xFFFFFF, i == wp_choice ? 256 : 40);
        st_thumb(SX(tx), SY(ty), i);
        hit(tx - 3, ty - 3, 134, 78, H_WALL, i);
    }
    if (!nwp) draw_text(F_UI, SX(x), SY(394), "Put images in the wallpapers folder and run make to add more.", 0x8E99A2, 225);
    draw_text(F_UI, SX(x), SY(430), "Accent color", 0xFFFFFF, 250);
    for (i = 0; i < 6; i++) {
        int cx = x + 22 + i * 62, cy = 466;
        disc(SX(cx), SY(cy), 20, 0, ACC1[i], ACC1[i], 256);
        if (i == accent) disc(SX(cx), SY(cy), 26, 22, 0xFFFFFF, 0xFFFFFF, 256);
        hit(cx - 28, cy - 28, 56, 56, H_ACC, i);
    }
    draw_text(F_UI, SX(x), SY(534), "Window style", 0xFFFFFF, 250);
    st_chips(x, 546, 168, 40, 16, WS_N, 4, win_theme, H_THEME);
    draw_text(F_UI, SX(x), SY(626), "Glass windows", 0xFFFFFF, 245);  st_toggle(x + 190, 608, win_glass, H_TGLASSW);
    draw_text(F_UI, SX(x + 290), SY(626), "App names", 0xFFFFFF, 245); st_toggle(x + 430, 608, show_names, H_TNAMES);
    draw_text(F_UI, SX(x + 520), SY(626), "Widgets", 0xFFFFFF, 245);   st_toggle(x + 640, 608, show_w, H_TWID);
}

/* ---- page: Devices (mouse + keyboard) ---- */
static const char *const KR_N[4] = { "Slow", "Normal", "Fast", "Max" };
static const char *const KD_N[3] = { "Short", "Mid", "Long" };
static void pg_dev(void) {
    char v[16], n[12]; int x = CX0;
    mspeed_str(v);
    draw_text(F_UI, SX(x), SY(188), "Mouse speed", 0xFFFFFF, 250); text_r(F_UI, SX(x + 700), SY(188), v, ui_acc, 250);
    set_slider(SX(x + 10), SY(206), 680, mspeed, "Slow", "Fast"); hit(x - 6, 190, 712, 56, H_MSL, 0);
    u2s(n, (u32)CSC[cur_level], 1); v[0] = 0; scat(v, n); scat(v, "%");
    draw_text(F_UI, SX(x), SY(286), "Cursor size", 0xFFFFFF, 250); text_r(F_UI, SX(x + 700), SY(286), v, ui_acc, 250);
    set_slider(SX(x + 10), SY(304), 680, cur_level, "Small", "Big"); hit(x - 6, 288, 712, 56, H_CSL, 0);
    draw_text(F_UI, SX(x + 470), SY(402), "Preview", 0x8E99A2, 225); draw_cursor_sample(SX(x + 560), SY(380));
    draw_text(F_UI, SX(x), SY(402), "Pointer acceleration", 0xFFFFFF, 245); st_toggle(x + 250, 384, accel_on, H_TACCEL);
    fill_rect(SX(x), SY(430), CW, 1, 0xFFFFFF, 30);
    draw_text(F_UI, SX(x), SY(468), "Keyboard repeat speed", 0xFFFFFF, 250);
    st_chips(x, 482, 96, 38, 10, KR_N, 4, kb_rate, H_KRATE);
    draw_text(F_UI, SX(x + 480), SY(468), "Delay", 0xFFFFFF, 250);
    { int i; for (i = 0; i < 3; i++) { set_chip(SX(x + 480 + i * 82), SY(482), 76, 38, KD_N[i], kb_delay == i); hit(x + 480 + i * 82, 482, 76, 38, H_KDELAY, i); } }
    draw_text(F_UI, SX(x), SY(562), "Test your keyboard", 0xAEB8BE, 235);
    set_field(SX(x), SY(574), CW, 52, set_edit == 4); hit(x, 574, CW, 52, H_TEST, 0);
    if (set_edit == 4) { int w = text_w(F_UI, edbuf); draw_text(F_UI, SX(x + 18), SY(608), edbuf, 0xFFFFFF, 250); fill_rect(SX(x + 20 + w), SY(588), 2, 24, 0xFFFFFF, 230); }
    else draw_text(F_UI, SX(x + 18), SY(608), "Click here and type", 0x6C7A84, 230);
}

/* ---- page: Time & language ---- */
static void pg_time(void) {
    struct tm_ t; char ts[16], ap[4], ds[40], a[12], b[12], c[12]; int x = CX0, i;
    rtc_time(&t); time_str(&t, ts, ap); date_str(&t, ds);
    draw_text(F_UI, SX(x), SY(188), "Time zone", 0xFFFFFF, 250);
    text_r(F_UI, SX(x + CW), SY(188), "PC clock is read as UTC", 0x6C7A84, 220);
    for (i = 0; i < 16; i++) {
        int cx = x + (i % 4) * 182, cy = 202 + (i / 4) * 46;
        set_chip(SX(cx), SY(cy), 174, 38, TZS[i].n, tz_idx == i); hit(cx, cy, 174, 38, H_TZ, i);
    }
    { int ex = draw_text(F_BIG, SX(x), SY(430), ts, ui_acc, 250); if (ap[0]) draw_text(F_UI, ex + 8, SY(430), ap, ui_acc, 250); }
    { char yr[8]; u2s(yr, (u32)t.year, 1); scat(ds, " "); scat(ds, yr); }
    text_r(F_UI, SX(x + CW), SY(428), ds, 0xAEB8BE, 240);
    fill_rect(SX(x), SY(448), CW, 1, 0xFFFFFF, 30);
    draw_text(F_UI, SX(x), SY(480), "Set date", 0xAEB8BE, 235);
    u2s(a, (u32)t.day, 1); { const char *mn = MONTHS[t.mon - 1]; b[0] = mn[0]; b[1] = mn[1]; b[2] = mn[2]; b[3] = 0; } u2s(c, (u32)t.year, 1);
    st_step(x, 494, 50, "Day", a, H_DAY);
    st_step(x + 236, 494, 76, "Month", b, H_MON);
    st_step(x + 504, 494, 52, "Year", c, H_YEAR);
    draw_text(F_UI, SX(x), SY(572), "Set time", 0xAEB8BE, 235);
    u2s(a, (u32)t.h, 2); u2s(b, (u32)t.m, 2);
    st_step(x, 586, 56, "Hour", a, H_HOUR);
    st_step(x + 236, 586, 84, "Minute", b, H_MIN);
    draw_text(F_UI, SX(x + 536), SY(613), "24-hour", 0xFFFFFF, 245); st_toggle(x + 660, 596, clock24, H_T24);
}

/* ---- page: Accounts ---- */
static void pg_acc(void) {
    int x = CX0, k;
    st_card(SX(x), SY(170), CW, 96);
    disc(SX(x + 56), SY(218), 30, 0, 0x4FA3FF, 0x2B6BE0, 256);
    disc(SX(x + 56), SY(210), 9, 0, 0xFFFFFF, 0xFFFFFF, 256); rrect(SX(x + 42), SY(222), 28, 16, 8, 0xFFFFFF, 256);
    text_fit(F_BIG, SX(x + 108), SY(210), uname, 480, 0xFFFFFF, 250);
    draw_text(F_UI, SX(x + 108), SY(244), "Local account", 0xAEB8BE, 235);
    draw_text(F_UI, SX(x), SY(310), "Display name", 0xAEB8BE, 235);
    set_field(SX(x), SY(322), 520, 52, set_edit == 1); hit(x, 322, 520, 52, H_NAME, 0);
    draw_text(F_UI, SX(x + 18), SY(356), set_edit == 1 ? edbuf : uname, 0xFFFFFF, 250);
    if (set_edit == 1) { int w = text_w(F_UI, edbuf); fill_rect(SX(x + 20 + w), SY(336), 2, 24, 0xFFFFFF, 230); }
    st_btn(x + 540, 322, 150, 52, set_edit == 1 ? "Save" : "Edit", set_edit == 1, H_NAMEB, 0);
    draw_text(F_UI, SX(x), SY(414), "Password", 0xAEB8BE, 235);
    set_field(SX(x), SY(426), 520, 52, set_edit == 2); hit(x, 426, 520, 52, H_PASS, 0);
    { const char *pw = set_edit == 2 ? edbuf : upass; int len = (int)slen(pw), vis = len > 16 ? 16 : len;
      for (k = 0; k < vis; k++) diamond(SX(x + 34 + k * 26), SY(452), 8, 0xFFFFFF, 256); }
    st_btn(x + 540, 426, 150, 52, set_edit == 2 ? "Save" : "Change", set_edit == 2, H_PASSB, 0);
    draw_text(F_UI, SX(x), SY(526), set_edit == 2 ? "Type a new password (4+ characters), then Enter" : set_edit == 1 ? "Type a name, then Enter" : set_msg, ui_acc, 235);
}

/* ---- page: Storage ---- */
static void pg_stor(void) {
    char a[24], b[24], c[24], n[12]; int x = CX0, y = 170, bw = CW - 36, ws, ss;
    u32 sys_b = (ST_LBA + 1u) * 512u, wp_b = nwp ? (1u + 8u * 64u + (u32)nwp * (wp_ver == 2 ? 12150u : 2112u)) * 512u : 0u;
    u32 tot_b = disk_mb ? disk_mb * 1048576u : 0u, used_b = sys_b + wp_b;
    st_card(SX(x), SY(y), CW, 120);
    if (disk_mb) { u2s(n, disk_mb, 1); a[0] = 0; scat(a, n); scat(a, " MB disk"); } else { a[0] = 0; scat(a, "Disk not found"); }
    draw_text(F_BIG, SX(x + 18), SY(y + 48), a, 0xFFFFFF, 250);
    rrect(SX(x + 18), SY(y + 70), bw, 22, 11, 0xFFFFFF, 40);
    if (tot_b && used_b < tot_b) {
        ss = (int)((sys_b >> 10) * (u32)bw / (tot_b >> 10)); ws = (int)((wp_b >> 10) * (u32)bw / (tot_b >> 10));
        if (ss < 6) ss = 6;
        rrect(SX(x + 18), SY(y + 70), ss + ws, 22, 11, 0xFF7AA8, ws ? 256 : 0);
        rrect(SX(x + 18), SY(y + 70), ss, 22, 11, ui_acc, 256);
    }
    fmt_mb(a, sys_b); fmt_mb(b, wp_b); c[0] = 0;
    if (tot_b > used_b) fmt_mb(c, tot_b - used_b); else scat(c, "-");
    disc(SX(x + 24), SY(y + 106), 6, 0, ui_acc, ui_acc, 256);  draw_text(F_UI, SX(x + 38), SY(y + 114), "System", 0xAEB8BE, 235);
    disc(SX(x + 170), SY(y + 106), 6, 0, 0xFF7AA8, 0xFF7AA8, 256); draw_text(F_UI, SX(x + 184), SY(y + 114), "Wallpapers", 0xAEB8BE, 235);
    y = 310;
    st_card(SX(x), SY(y), CW, 208);
    st_row(SX(x), SY(y), CW, "System files", a, 0xFFFFFF, 0); st_sep(SX(x), SY(y + 52), CW);
    st_row(SX(x), SY(y + 52), CW, "Photo wallpapers", b, 0xFFFFFF, 0); st_sep(SX(x), SY(y + 104), CW);
    st_row(SX(x), SY(y + 104), CW, "Free space", c, 0x7CF29C, 0); st_sep(SX(x), SY(y + 156), CW);
    st_row(SX(x), SY(y + 156), CW, "Saved settings", save_state > 0 ? "Saved on disk" : save_state < 0 ? "Not saved (no disk)" : "Not saved yet", save_state > 0 ? 0x7CF29C : 0xFF8A80, 0);
    draw_text(F_UI, SX(x), SY(y + 250), "File storage arrives with the real file system.", 0x8E99A2, 225);
}

/* ---- page: Power & lock ---- */
static void pg_power(void) {
    int x = CX0;
    st_card(SX(x), SY(170), CW, 120);
    draw_text(F_UI, SX(x + 18), SY(203), "Lock the screen after", 0xFFFFFF, 245);
    st_chips(x + 18, 222, 130, 42, 12, AL_N, 5, autolock_lvl, H_ALOCK);
    st_card(SX(x), SY(310), CW, 120);
    draw_text(F_UI, SX(x + 18), SY(343), "Shut down automatically after being idle", 0xFFFFFF, 245);
    st_chips(x + 18, 362, 130, 42, 12, AO_N, 5, autooff_lvl, H_AOFF);
    st_btn(x, 470, 220, 56, "Lock screen", 0, H_LOCK, 0);
    st_btn(x + 250, 470, 220, 56, "Restart", 0, H_RESTART, 0);
    st_btn(x + 500, 470, 220, 56, "Shut down", 0, H_OFF, 0);
}

/* ---- page: About ---- */
static void pg_about(void) {
    char cpu[64], hs[16], r[40], d[24], n[12], v[16]; const char *acc; u32 acol; int x = CX0, y = 262;
    static const char *const LB[5] = { "Processor", "Display", "Disk", "Running on", "Uptime" };
    draw_logo(SX(x), SY(166), 72, 84, 256);
    draw_text(F_BIG, SX(x + 100), SY(206), "Nexora OS", 0xFFFFFF, 250);
    draw_text(F_UI, SX(x + 100), SY(238), "Version 1.0", 0xAEB8BE, 230);
    cpu_brand(cpu); acc_name(hs, &acc, &acol);
    u2s(n, (u32)W, 1); r[0] = 0; scat(r, n); scat(r, " x "); u2s(n, (u32)H, 1); scat(r, n);
    if (disk_mb) { u2s(n, disk_mb, 1); d[0] = 0; scat(d, n); scat(d, " MB"); } else { d[0] = 0; scat(d, "not found"); }
    u2s(n, ms_now() / 60000u, 1); v[0] = 0; scat(v, n); scat(v, " min");
    st_card(SX(x), SY(y), CW, 260);
    st_row(SX(x), SY(y), CW, LB[0], cpu, 0xFFFFFF, 0); st_sep(SX(x), SY(y + 52), CW);
    st_row(SX(x), SY(y + 52), CW, LB[1], r, 0xFFFFFF, 0); st_sep(SX(x), SY(y + 104), CW);
    st_row(SX(x), SY(y + 104), CW, LB[2], d, 0xFFFFFF, 0); st_sep(SX(x), SY(y + 156), CW);
    st_row(SX(x), SY(y + 156), CW, LB[3], acc, acol, 0); st_sep(SX(x), SY(y + 208), CW);
    st_row(SX(x), SY(y + 208), CW, LB[4], v, 0xFFFFFF, 0);
    st_btn(x, 560, 300, 52, reset_armed ? "Click again to confirm" : "Reset all settings", reset_armed, H_RESET, 0);
}

static void app_settings(void) {
    int i, sr[6], ns = 0;
    nhit = 0;
    if (save_state > 0) text_r(F_UI, SX(AW - 120), SY(30), "Saved to disk", 0x7CF29C, 230);
    else if (save_state < 0) text_r(F_UI, SX(AW - 120), SY(30), "Not saved (no disk)", 0xFF8A80, 230);
    /* sidebar: profile + pages */
    disc(SX(40), SY(86), 22, 0, 0x4FA3FF, 0x2B6BE0, 256);
    disc(SX(40), SY(80), 6, 0, 0xFFFFFF, 0xFFFFFF, 256); rrect(SX(30), SY(88), 20, 12, 6, 0xFFFFFF, 256);
    text_fit(F_UI, SX(74), SY(84), uname, 150, 0xFFFFFF, 250);
    draw_text(F_UI, SX(74), SY(106), "Local account", 0x8E99A2, 225);
    for (i = 0; i < NPG; i++) {
        int y = 124 + i * 50;
        if (i == set_tab) { rrect(SX(12), SY(y), 228, 44, 10, 0xFFFFFF, 26); rrect(SX(12), SY(y + 11), 4, 22, 2, ui_acc, 256); }
        pg_icon(i, SX(44), SY(y + 22));
        draw_text(F_UI, SX(70), SY(y + 30), PGN[i], 0xFFFFFF, i == set_tab ? 255 : 215);
        hit(12, y, 228, 44, H_PAGE, i);
    }
    fill_rect(SX(250), SY(56), 1, AH - 72, 0xFFFFFF, 26);
    /* search */
    set_field(SX(CX0), SY(56), CW, 42, set_edit == 3); hit(CX0, 56, CW, 42, H_SEARCH, 0);
    disc(SX(CX0 + 20), SY(75), 8, 6, 0x8E99A2, 0x8E99A2, 240); line(SX(CX0 + 26), SY(81), SX(CX0 + 31), SY(86), 2, 0x8E99A2, 240);
    if (set_edit == 3) { int w = text_w(F_UI, edbuf); draw_text(F_UI, SX(CX0 + 44), SY(85), edbuf, 0xFFFFFF, 250); fill_rect(SX(CX0 + 46 + w), SY(66), 2, 22, 0xFFFFFF, 230); }
    else draw_text(F_UI, SX(CX0 + 44), SY(85), "Find a setting", 0x6C7A84, 230);
    /* the page */
    st_title(PGN[set_tab]);
    switch (set_tab) {
    case 0: pg_home(); break;
    case 1: pg_system(); break;
    case 2: pg_net(); break;
    case 3: pg_pers(); break;
    case 4: pg_dev(); break;
    case 5: pg_time(); break;
    case 6: pg_acc(); break;
    case 7: pg_stor(); break;
    case 8: pg_power(); break;
    default: pg_about(); break;
    }
    /* search results drop down over the page */
    if (set_edit == 3 && edn > 0) {
        ns = srch_find(sr, 6);
        rrect(SX(CX0), SY(104), CW, (ns ? ns : 1) * 44 + 16, 14, ACC2[accent], 90);
        rrect(SX(CX0 + 1), SY(105), CW - 2, (ns ? ns : 1) * 44 + 14, 13, mix(th_bg(), 0x000000, 40), 252);
        hit(CX0, 104, CW, (ns ? ns : 1) * 44 + 16, H_NONE, 0);
        if (!ns) draw_text(F_UI, SX(CX0 + 20), SY(142), "No settings found", 0x8E99A2, 235);
        for (i = 0; i < ns; i++) {
            int y = 112 + i * 44;
            draw_text(F_UI, SX(CX0 + 20), SY(y + 29), SRCH[sr[i]].n, 0xFFFFFF, 248);
            text_r(F_UI, SX(CX0 + CW - 20), SY(y + 29), PGN[SRCH[sr[i]].pg], 0x8E99A2, 230);
            hit(CX0 + 6, y, CW - 12, 44, H_SRES, SRCH[sr[i]].pg);
        }
    }
}
static void settings_commit(void) {                     /* Enter pressed in a text field */
    int i;
    if (set_edit == 1) {
        if (edn > 0) { for (i = 0; i <= edn; i++) uname[i] = edbuf[i]; set_msg = "Name saved"; st_dirty = 1; }
        else set_msg = "Name cannot be empty";
        set_edit = 0;
    } else if (set_edit == 2) {
        if (edn >= 4) { for (i = 0; i <= edn; i++) upass[i] = edbuf[i]; set_msg = "Password changed"; st_dirty = 1; set_edit = 0; }
        else set_msg = "Password needs at least 4 characters";
    } else if (set_edit == 3) {                          /* Enter in the search box opens the first result */
        int sr[6]; if (srch_find(sr, 6) > 0) { set_tab = SRCH[sr[0]].pg; set_edit = 0; set_msg = ""; reset_armed = 0; }
    } else if (set_edit == 4) { edn = 0; edbuf[0] = 0; }
}
static void st_page(int p) { set_tab = p; set_edit = 0; set_msg = ""; reset_armed = 0; }
static void rtc_step(int id, int d) {                    /* date / time steppers */
    struct tm_ t; int y, mo, dd, h, m;
    rtc_time(&t); y = t.year; mo = t.mon; dd = t.day; h = t.h; m = t.m;
    if (id == H_DAY) { int n = dim(y, mo); dd = (dd - 1 + d + n) % n + 1; }
    else if (id == H_MON) { mo = (mo - 1 + d + 12) % 12 + 1; if (dd > dim(y, mo)) dd = dim(y, mo); }
    else if (id == H_YEAR) { y += d; if (y < 2000) y = 2099; if (y > 2099) y = 2000; if (dd > dim(y, mo)) dd = dim(y, mo); }
    else if (id == H_HOUR) h = (h + d + 24) % 24;
    else m = (m + d + 60) % 60;
    rtc_set_local(y, mo, dd, h, m);
}
static void settings_click(int rx, int ry) {
    int i, id = H_NONE, a = 0, hx = 0, found = 0;
    for (i = nhit - 1; i >= 0; i--) if (inrect(rx, ry, hits[i].x, hits[i].y, hits[i].w, hits[i].h)) { id = hits[i].id; a = hits[i].a; hx = hits[i].x; found = 1; break; }
    if ((set_edit == 3 || set_edit == 4) && id != H_SEARCH && id != H_TEST && !(set_edit == 3 && found && id == H_NONE)) set_edit = 0;
    if (id != H_RESET) reset_armed = 0;
    switch (id) {
    case H_PAGE: case H_GOTO: case H_SRES: st_page(a); break;
    case H_SEARCH: if (set_edit != 3) { set_edit = 3; edbuf[0] = 0; edn = 0; } break;
    case H_T24: clock24 ^= 1; st_dirty = 1; refresh_all(); return;
    case H_TWID: show_w ^= 1; st_dirty = 1; refresh_all(); return;
    case H_TNAMES: show_names ^= 1; st_dirty = 1; break;
    case H_TGLASSW: win_glass ^= 1; st_dirty = 1; break;
    case H_TACCEL: accel_on ^= 1; st_dirty = 1; break;
    case H_WALL:
        if (a != wp_choice) {
            if (a >= 2 || (a == 0 && bw_night < H) || (a == 1 && bw_dune < H)) loading_toast("Loading wallpaper...");
            wp_select(a); st_dirty = 1; refresh_all(); return;
        }
        break;
    case H_ACC: if (a != accent) { accent = a; st_dirty = 1; refresh_all(); return; } break;
    case H_THEME: win_theme = a; st_dirty = 1; break;
    case H_ANIM: anim_lvl = a; st_dirty = 1; break;
    case H_MSL: case H_CSL: {
        int v = ((rx - (hx + 16)) * 4 + 340) / 680;
        if (v < 0) v = 0; if (v > 4) v = 4;
        if (id == H_MSL) mspeed = v; else if (v != cur_level) { cur_level = v; cursor_resize(); }
        st_dirty = 1; break; }
    case H_KRATE: kb_rate = a; st_dirty = 1; kbd_apply(); break;
    case H_KDELAY: kb_delay = a; st_dirty = 1; kbd_apply(); break;
    case H_TEST: if (set_edit != 4) { set_edit = 4; edbuf[0] = 0; edn = 0; } break;
    case H_TZ: tz_idx = a; st_dirty = 1; refresh_all(); return;
    case H_DAY: case H_MON: case H_YEAR: case H_HOUR: case H_MIN: rtc_step(id, a); refresh_all(); return;
    case H_NAME: case H_NAMEB:
        if (set_edit == 1 && id == H_NAMEB) settings_commit();
        else if (set_edit != 1) { set_edit = 1; for (i = 0; uname[i]; i++) edbuf[i] = uname[i]; edbuf[i] = 0; edn = i; set_msg = ""; }
        break;
    case H_PASS: case H_PASSB:
        if (set_edit == 2 && id == H_PASSB) settings_commit();
        else if (set_edit != 2) { set_edit = 2; edbuf[0] = 0; edn = 0; set_msg = ""; }
        break;
    case H_ALOCK: autolock_lvl = a; st_dirty = 1; last_input = ms_now(); break;
    case H_AOFF: autooff_lvl = a; st_dirty = 1; last_input = ms_now(); break;
    case H_LOCK: want_lock = 1; return;
    case H_RESTART: power_restart(); return;
    case H_OFF: power_off(); return;
    case H_RESET: if (!reset_armed) reset_armed = 1; else { reset_armed = 0; settings_reset(); return; } break;
    default: break;
    }
    dyn_redraw();
}
/* ------------------------------------------------------------------ Paint */
#define PT_CW   848
#define PT_CH   440
#define PT_X    26
#define PT_Y    134
#define PT_C    ((u8 *)FS_PTR(0x80000))            /* canvas: one colour number (0..15) per pixel */
#define PT_STK  ((u32 *)FS_PTR(0xE0000))           /* flood-fill stack */
#define PT_STKN 8192
#define PT_FILE ((u8 *)FS_PTR(0x100000))           /* picture file as saved (run-length packed), up to 1 MB */
#define PT_FMAX 0x100000u
static const u32 PT_PAL[16] = { 0x000000, 0xFFFFFF, 0x7F7F7F, 0xC3C3C3, 0xE53935, 0xFB8C00, 0xFDD835, 0x7CB342, 0x00897B, 0x00ACC1, 0x1E88E5, 0x3949AB, 0x8E24AA, 0xD81B60, 0x6D4C41, 0xF8BBD0 };
static const int PT_R[3] = { 1, 3, 7 };
static const char *PT_BL[9] = { "Pen", "Eraser", "Fill", "S", "M", "L", "Clear", "Save", "Open" };
static const int   PT_BW[9] = { 64, 84, 64, 34, 34, 34, 80, 80, 80 };
static int pt_tool, pt_col, pt_size = 1, pt_down, pt_lx, pt_ly, pt_dirty, pt_mode, pt_edn, pt_fresh, pt_warn;
static u32 pt_ino, pt_dir = FS_ROOT;
static char pt_name[28], pt_ed[32];
static const char *pt_msg = "";

static void pt_init(void) {
    u32 d;
    memset(PT_C, 1, PT_CW * PT_CH);
    pt_ready = 1; pt_ino = 0; pt_name[0] = 0; pt_dirty = 0; pt_down = 0; pt_warn = 0; pt_msg = "";
    d = fs_state == 1 ? fs_lookup(FS_ROOT, "Pictures", 0, 0) : 0;
    pt_dir = d ? d : FS_ROOT;
}
static int has_nxp(const char *n) { int l = slen(n); return l > 4 && n[l - 4] == '.' && lc(n[l - 3]) == 'n' && lc(n[l - 2]) == 'x' && lc(n[l - 1]) == 'p'; }
static void pt_stamp(int cx, int cy, int r, u8 idx) {          /* paints into the canvas AND into the picture of the screen */
    int y, x; u32 col = PT_PAL[idx & 15];
    for (y = cy - r; y <= cy + r; y++) {
        if (y < 0 || y >= PT_CH) continue;
        for (x = cx - r; x <= cx + r; x++) {
            if (x < 0 || x >= PT_CW) continue;
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) > r * r + r / 2) continue;
            PT_C[y * PT_CW + x] = idx;
            BACK[(u32)(ay + PT_Y + y) * (u32)W + (u32)(ax + PT_X + x)] = col;
        }
    }
}
static void pt_line(int x0, int y0, int x1, int y1) {
    int dx = x1 - x0, dy = y1 - y0, adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy, n = adx > ady ? adx : ady, i, r = PT_R[pt_size];
    int bx0 = (x0 < x1 ? x0 : x1) - r, by0 = (y0 < y1 ? y0 : y1) - r, bx1 = (x0 > x1 ? x0 : x1) + r, by1 = (y0 > y1 ? y0 : y1) + r;
    u8 idx = pt_tool == 1 ? 1 : (u8)pt_col;
    for (i = 0; i <= n; i++) pt_stamp(n ? x0 + dx * i / n : x0, n ? y0 + dy * i / n : y0, r, idx);
    if (bx0 < 0) bx0 = 0; if (by0 < 0) by0 = 0; if (bx1 > PT_CW - 1) bx1 = PT_CW - 1; if (by1 > PT_CH - 1) by1 = PT_CH - 1;
    if (bx1 >= bx0 && by1 >= by0) present(ax + PT_X + bx0, ay + PT_Y + by0, bx1 - bx0 + 1, by1 - by0 + 1);
}
static void pt_move(void) { int x = mx - (ax + PT_X), y = my - (ay + PT_Y); pt_line(pt_lx, pt_ly, x, y); pt_lx = x; pt_ly = y; }
static void pt_fill(int sx, int sy, u8 nc) {                   /* paint bucket: fills the area of one colour, line by line */
    u8 *c = PT_C; u32 *stk = PT_STK; int sp = 0; u8 oc = c[sy * PT_CW + sx];
    if (oc == nc) return;
    stk[sp++] = (u32)(sy * PT_CW + sx);
    while (sp > 0) {
        u32 p = stk[--sp]; int x = (int)(p % PT_CW), y = (int)(p / PT_CW), xl = x, xr = x, i, d;
        if (c[p] != oc) continue;
        while (xl > 0 && c[y * PT_CW + xl - 1] == oc) xl--;
        while (xr < PT_CW - 1 && c[y * PT_CW + xr + 1] == oc) xr++;
        for (i = xl; i <= xr; i++) c[y * PT_CW + i] = nc;
        for (d = -1; d <= 1; d += 2) {
            int yy = y + d, in = 0;
            if (yy < 0 || yy >= PT_CH) continue;
            for (i = xl; i <= xr; i++) {
                if (c[yy * PT_CW + i] == oc) { if (!in) { if (sp < PT_STKN) stk[sp++] = (u32)(yy * PT_CW + i); in = 1; } }
                else in = 0;
            }
        }
    }
}
static u32 pt_encode(void) {                                   /* "NXP1", width, height, then (count, colour) pairs */
    u8 *o = PT_FILE; u32 n = 8, i = 0, total = PT_CW * PT_CH;
    o[0] = 'N'; o[1] = 'X'; o[2] = 'P'; o[3] = '1'; o[4] = PT_CW & 255; o[5] = PT_CW >> 8; o[6] = PT_CH & 255; o[7] = PT_CH >> 8;
    while (i < total) { u8 v = PT_C[i]; u32 run = 1; while (i + run < total && PT_C[i + run] == v && run < 255) run++; o[n++] = (u8)run; o[n++] = v; i += run; }
    return n;
}
static const char *pt_decode(u32 len) {                        /* 0 = ok, else why not */
    u8 *f = PT_FILE; u32 i = 8, pos = 0, total = PT_CW * PT_CH;
    if (len < 10 || f[0] != 'N' || f[1] != 'X' || f[2] != 'P' || f[3] != '1') return "Not a Nexora picture";
    if ((f[4] | (f[5] << 8)) != PT_CW || (f[6] | (f[7] << 8)) != PT_CH) return "Picture has a different size";
    while (i + 1 < len) {
        u32 run = f[i], v = f[i + 1]; i += 2;
        if (!run || v > 15 || pos + run > total) return "Picture file is damaged";
        memset(PT_C + pos, (int)v, run); pos += run;
    }
    return pos == total ? 0 : "Picture file is damaged";
}
static const char *pt_load(u32 ino, const char *name, u32 dir) {
    int n, i; const char *e;
    if (pt_dirty) return "Paint has unsaved changes. Save them first";
    if (fs_in[ino].size > PT_FMAX) return "File is too big";
    n = fs_read(ino, PT_FILE, PT_FMAX);
    if (n < 0) return "Disk error";
    if (!pt_ready) pt_init();
    e = pt_decode((u32)n);
    if (e) { memset(PT_C, 1, PT_CW * PT_CH); pt_ino = 0; return e; }
    pt_ino = ino; pt_dir = dir; pt_dirty = 0; pt_warn = 0; pt_msg = "";
    for (i = 0; i < 27 && name[i]; i++) pt_name[i] = name[i];
    pt_name[i] = 0;
    return 0;
}
static void pt_commit(void) {
    int r, l; u32 ino;
    pt_ed[pt_edn] = 0;
    if (!has_nxp(pt_ed)) { if (pt_edn > 22) { pt_msg = "Name is too long"; return; } scat(pt_ed, ".nxp"); }
    r = fs_create(pt_dir, pt_ed, FS_FILE);
    if (r == FS_EEXIST) {
        ino = fs_lookup(pt_dir, pt_ed, 0, 0);
        if (!ino || fs_in[ino].type != FS_FILE) { pt_msg = "A folder already has that name"; return; }
        r = (int)ino;
    } else if (r < 0) { pt_msg = fs_err(r); return; }
    ino = (u32)r;
    l = fs_write_file(ino, PT_FILE, (u32)0);                    /* placeholder so the encode below sees a fresh file */
    { u32 n = pt_encode(); l = fs_write_file(ino, PT_FILE, n); }
    if (l < 0) { pt_msg = fs_err(l); return; }
    pt_ino = ino; pt_dirty = 0; pt_mode = 0; pt_warn = 0; pt_msg = "Saved";
    { int i; for (i = 0; i < 27 && pt_ed[i]; i++) pt_name[i] = pt_ed[i]; pt_name[i] = 0; }
    ex_load();
}
static void pt_save(int as) {
    if (fs_state != 1) { pt_msg = "No data disk"; return; }
    pt_warn = 0;
    if (!as && pt_ino && fs_lookup(pt_dir, pt_name, 0, 0) == pt_ino) {
        u32 n = pt_encode(); int r = fs_write_file(pt_ino, PT_FILE, n);
        if (r < 0) pt_msg = fs_err(r); else { pt_dirty = 0; pt_msg = "Saved"; ex_load(); }
        return;
    }
    pt_mode = 1; pt_ed[0] = 0; scat(pt_ed, pt_name[0] ? pt_name : "Drawing.nxp"); pt_edn = slen(pt_ed); pt_msg = ""; pt_fresh = 1;
}
static void pt_edit_key(int c) {
    if (c == 27) { pt_mode = 0; pt_msg = ""; }
    else if (c == 10) pt_commit();
    else if (c == 8) { pt_fresh = 0; if (pt_edn) pt_ed[--pt_edn] = 0; }
    else if (c >= 32 && c < 127) { if (pt_fresh) { pt_edn = 0; pt_ed[0] = 0; } if (pt_edn < 27) { pt_ed[pt_edn++] = (char)c; pt_ed[pt_edn] = 0; } pt_fresh = 0; }
}
static int pt_key(int c) {                                       /* 0 nothing, 1 redraw */
    if (c == CTRL('s')) { pt_save(0); return 1; }
    if (c == 'p') { pt_tool = 0; return 1; }
    if (c == 'e') { pt_tool = 1; return 1; }
    if (c == 'f') { pt_tool = 2; return 1; }
    if (c == '[' && pt_size > 0) { pt_size--; return 1; }
    if (c == ']' && pt_size < 2) { pt_size++; return 1; }
    return 0;
}
static int pt_click(int rx, int ry) {                            /* 1 = redraw, 2 = nothing more to do */
    int i, bx = 16;
    if (pt_mode) {
        if (ry >= 52 && ry < 86) { if (inrect(rx, ry, AW - 196, 52, 80, 34)) pt_commit(); else if (inrect(rx, ry, AW - 108, 52, 90, 34)) { pt_mode = 0; pt_msg = ""; } }
        return 1;
    }
    if (ry >= 52 && ry < 86) {
        for (i = 0; i < 9; i++) {
            if (rx >= bx && rx < bx + PT_BW[i]) {
                if (i < 3) pt_tool = i; else if (i < 6) pt_size = i - 3;
                else if (i == 6) { if (pt_dirty && !pt_warn) { pt_warn = 1; pt_msg = "Unsaved drawing. Click Clear again to erase it"; } else { pt_init(); } }
                else if (i == 7) pt_save(0);
                else { launch(0); return 2; }
                break;
            }
            bx += PT_BW[i] + 8;
        }
        return 1;
    }
    if (ry >= 96 && ry < 128) { i = (rx - 16) / 36; if (i >= 0 && i < 16 && (rx - 16) % 36 < 30) { pt_col = i; if (pt_tool == 1) pt_tool = 0; } return 1; }
    if (inrect(rx, ry, PT_X, PT_Y, PT_CW, PT_CH)) {
        int x = rx - PT_X, y = ry - PT_Y;
        pt_warn = 0; pt_msg = "";
        if (pt_tool == 2) { pt_fill(x, y, (u8)pt_col); pt_dirty = 1; return 1; }
        if (!pt_dirty) { pt_dirty = 1; dyn_redraw(); }
        pt_down = 1; pt_lx = x; pt_ly = y; pt_line(x, y, x, y); cursor_draw();
        return 2;
    }
    return 1;
}
static void app_paint(void) {
    int x = ax + 16, i, bx = x, yy; char st[40];
    if (!pt_ready) pt_init();
    if (pt_mode) {
        int k;
        rrect(x, ay + 52, AW - 32, 34, 8, ui_acc, 40);
        draw_text(F_UI, x + 14, ay + 76, "Save as:", 0xDDE6EA, 245);
        rrect(x + 110, ay + 55, AW - 32 - 110 - 196, 28, 6, 0x04080B, 230);
        k = draw_text(F_UI, x + 120, ay + 76, pt_ed, 0xFFFFFF, 250);
        fill_rect(k + 1, ay + 59, 2, 20, ui_acc, 256);
        fs_btn(ax + AW - 196, ay + 52, 80, "Save", 1, 0);
        fs_btn(ax + AW - 108, ay + 52, 90, "Cancel", 1, 0);
    } else {
        for (i = 0; i < 9; i++) {
            int sel = i < 3 ? pt_tool == i : i < 6 ? pt_size == i - 3 : 0;
            fs_btn(bx, ay + 52, PT_BW[i], PT_BL[i], i != 7 || fs_state == 1, sel ? ui_acc : 0);
            bx += PT_BW[i] + 8;
        }
        st[0] = 0; scat(st, pt_name[0] ? pt_name : "Untitled"); if (pt_dirty) scat(st, " *");
        text_r(F_UI, x + AW - 32, ay + 76, st, 0xAFC0C8, 240);
    }
    for (i = 0; i < 16; i++) {
        int sx = x + i * 36, sy = ay + 96;
        if (i == pt_col && pt_tool != 1) rrect(sx - 3, sy - 3, 36, 36, 10, 0xFFFFFF, 220);
        rrect(sx, sy, 30, 30, 8, PT_PAL[i], 256);
    }
    rrect(ax + PT_X - 3, ay + PT_Y - 3, PT_CW + 6, PT_CH + 6, 6, 0xFFFFFF, 40);
    for (yy = 0; yy < PT_CH; yy++) {
        u32 *d = BACK + (u32)(ay + PT_Y + yy) * (u32)W + (u32)(ax + PT_X); const u8 *s = PT_C + yy * PT_CW;
        for (i = 0; i < PT_CW; i++) d[i] = PT_PAL[s[i] & 15];
    }
    if (pt_msg[0]) text_r(F_UI, x + AW - 32, ay + AH - 14, pt_msg, 0xF2B84B, 245);
    else text_r(F_UI, x + AW - 32, ay + AH - 14, "P pen  E eraser  F fill  [ ] size  Ctrl+S save", 0x6C7A84, 220);
}

/* ------------------------------------------------------------------ Snake */
#define SN_W    30
#define SN_H    18
#define SN_CELL 24
static u8 sn_x[SN_W * SN_H], sn_y[SN_W * SN_H];
static int sn_dir, sn_q[2], sn_nq, sn_fx, sn_fy, sn_score;
static u32 sn_t, sn_seed = 2463534242u;
static u32 sn_rand(void) { sn_seed ^= sn_seed << 13; sn_seed ^= sn_seed >> 17; sn_seed ^= sn_seed << 5; return sn_seed; }
static int sn_on(int x, int y) { int i; for (i = 0; i < sn_len; i++) if (sn_x[i] == x && sn_y[i] == y) return 1; return 0; }
static void sn_food(void) {
    int t, x, y;
    for (t = 0; t < 300; t++) { x = (int)(sn_rand() % SN_W); y = (int)(sn_rand() % SN_H); if (!sn_on(x, y)) { sn_fx = x; sn_fy = y; return; } }
    for (y = 0; y < SN_H; y++) for (x = 0; x < SN_W; x++) if (!sn_on(x, y)) { sn_fx = x; sn_fy = y; return; }
}
static void sn_new(void) {
    int i;
    sn_len = 3; for (i = 0; i < 3; i++) { sn_x[i] = (u8)(SN_W / 2 - i); sn_y[i] = (u8)(SN_H / 2); }
    sn_dir = 1; sn_nq = 0; sn_score = 0; sn_state = 0; sn_seed ^= ms_now() * 2654435761u; if (!sn_seed) sn_seed = 1;
    sn_food();
}
static u32 sn_delay(void) { int d = 150 - sn_score * 3; return (u32)(d < 70 ? 70 : d); }
static void sn_step(void) {
    static const int DX[4] = { 0, 1, 0, -1 }, DY[4] = { -1, 0, 1, 0 };
    int nx, ny, i, eat;
    if (sn_nq) { sn_dir = sn_q[0]; sn_q[0] = sn_q[1]; sn_nq--; }
    nx = sn_x[0] + DX[sn_dir]; ny = sn_y[0] + DY[sn_dir];
    if (nx < 0 || nx >= SN_W || ny < 0 || ny >= SN_H) { sn_state = 3; return; }
    eat = nx == sn_fx && ny == sn_fy;
    for (i = 0; i < sn_len - (eat ? 0 : 1); i++) if (sn_x[i] == nx && sn_y[i] == ny) { sn_state = 3; return; }
    if (eat && sn_len < SN_W * SN_H) sn_len++;
    for (i = sn_len - 1; i > 0; i--) { sn_x[i] = sn_x[i - 1]; sn_y[i] = sn_y[i - 1]; }
    sn_x[0] = (u8)nx; sn_y[0] = (u8)ny;
    if (eat) {
        sn_score++;
        if (sn_score > snake_hi) { snake_hi = sn_score; st_dirty = 1; }
        if (sn_len >= SN_W * SN_H) { sn_state = 3; return; }
        sn_food();
    }
}
static void sn_turn(int d) {
    int last = sn_nq ? sn_q[sn_nq - 1] : sn_dir;
    if (d == last || d == ((last + 2) & 3)) return;
    if (sn_nq < 2) sn_q[sn_nq++] = d;
}
static void sn_start(void) { if (sn_state == 3) sn_new(); sn_state = 1; sn_t = ms_now() + sn_delay(); }
static int sn_key(int c) {                                       /* 0 nothing, 1 redraw */
    if (c == 0x110 || c == 'w') { sn_turn(0); return 0; }
    if (c == 0x117 || c == 'd') { sn_turn(1); return 0; }
    if (c == 0x111 || c == 's') { sn_turn(2); return 0; }
    if (c == 0x116 || c == 'a') { sn_turn(3); return 0; }
    if (c == ' ' || c == 10 || c == 'p') {
        if (sn_state == 1) sn_state = 2; else sn_start();
        return 1;
    }
    return 0;
}
static void app_snake(void) {
    int bx = ax + (AW - SN_W * SN_CELL) / 2, by = ay + 96, i; char b[40], n[12];
    b[0] = 0; scat(b, "Score "); u2s(n, (u32)sn_score, 1); scat(b, n);
    draw_text(F_BIG, ax + 30, ay + 82, b, 0xFFFFFF, 250);
    b[0] = 0; scat(b, "Best "); u2s(n, (u32)snake_hi, 1); scat(b, n);
    text_r(F_BIG, ax + AW - 30, ay + 82, b, 0xF2B84B, 245);
    rrect(bx - 4, by - 4, SN_W * SN_CELL + 8, SN_H * SN_CELL + 8, 12, 0xFFFFFF, 30);
    rrect(bx, by, SN_W * SN_CELL, SN_H * SN_CELL, 8, 0x070C10, 240);
    disc(bx + sn_fx * SN_CELL + SN_CELL / 2, by + sn_fy * SN_CELL + SN_CELL / 2, 9, 0, 0xFF6B6B, 0xC62828, 256);
    for (i = sn_len - 1; i >= 0; i--) {
        int cx = bx + sn_x[i] * SN_CELL + 2, cy = by + sn_y[i] * SN_CELL + 2;
        if (i == 0) rrect(cx, cy, SN_CELL - 4, SN_CELL - 4, 8, 0x9DF7B5, 256);
        else rrect(cx, cy, SN_CELL - 4, SN_CELL - 4, 7, mix(0x3FBF73, 0x1E8A4C, (u32)(i * 256 / sn_len)), 256);
    }
    if (sn_state != 1) {
        rrect(bx + 140, by + 150, SN_W * SN_CELL - 280, 130, 16, 0x000000, 190);
        if (sn_state == 3) {
            text_c(F_BIG, bx + SN_W * SN_CELL / 2, by + 196, "Game over", 0xFFFFFF, 250);
            b[0] = 0; scat(b, "Score "); u2s(n, (u32)sn_score, 1); scat(b, n); text_c(F_UI, bx + SN_W * SN_CELL / 2, by + 232, b, 0xF2B84B, 245);
            text_c(F_UI, bx + SN_W * SN_CELL / 2, by + 262, "Press Space to play again", 0xAFC0C8, 240);
        } else {
            text_c(F_BIG, bx + SN_W * SN_CELL / 2, by + 206, sn_state == 2 ? "Paused" : "Snake", 0xFFFFFF, 250);
            text_c(F_UI, bx + SN_W * SN_CELL / 2, by + 250, "Press Space to start", 0xAFC0C8, 240);
        }
    }
    text_c(F_UI, ax + AW / 2, ay + AH - 14, "Arrow keys or W A S D to steer     Space = pause", 0x6C7A84, 225);
}

/* ------------------------------------------------------------------ Task Manager */
static void dyn_redraw_ex(int anim_app, int anim_menu);
#define TM_N 60
static u8 tm_cpu[TM_N];                             /* one load sample per second */
static int tm_cnt, tm_now, tm_confirm = -1;
static u32 tm_idle, tm_t0;
static void tm_tick(void) {                         /* called every pass of the desktop loop */
    u32 now = ms_now(), el = now - tm_t0;
    if (el < 1000) return;
    { int busy = 100 - (int)(tm_idle * 100 / el); if (busy < 0) busy = 0; if (busy > 100) busy = 100; tm_now = busy; tm_cpu[tm_cnt % TM_N] = (u8)busy; tm_cnt++; }
    tm_idle = 0; tm_t0 = now;
    if (open_app == 5 && !(mbtn & 1) && !drag) dyn_redraw();
}
static u32 tm_mem_bytes(int part) {                 /* what Nexora has set aside, from the real buffer sizes */
    u32 sb = (u32)W * (u32)H * 4u;
    switch (part) {
    case 0: return 3u * sb;                                                        /* screen: back buffer, saved desktop, scratch */
    case 1: return sb * ((bw_dune >= H ? 1u : 0u) + (bw_night >= H ? 1u : 0u) + (wp_choice >= 2 ? 1u : 0u));   /* wallpapers built so far */
    case 2: return 9u * TW_ * TH_ * 4u;                                            /* wallpaper previews */
    case 3: return 1700000u * 4u;                                                  /* animation pictures */
    default: return 0x70000u;                                                      /* file system cache + Explorer / Notepad buffers */
    }
}
static void tm_app_info(int i, const char **st, char *info, u32 *col, int *can_end) {
    char n[12];
    info[0] = 0; *can_end = 1; *col = 0x8E99A2; *st = "Not running";
    if (open_app == i) { *st = "Running"; *col = 0x7CF29C; if (i == 5) scat(info, "This window"); }
    switch (i) {
    case 0:
        if (open_app != 0 && ex_dep > 0) { *st = "Background"; *col = 0xAFC0C8; scat(info, "In folder "); scat(info, ex_nm[ex_dep - 1]); }
        break;
    case 1:
        if (np_dirty) { *st = "Unsaved text"; *col = 0xF2B84B; u2s(n, (u32)nplen, 1); scat(info, n); scat(info, " characters not saved"); }
        else if (open_app != 1 && (nplen || np_name[0])) { *st = "Background"; *col = 0xAFC0C8; scat(info, np_name[0] ? np_name : "Untitled"); }
        break;
    case 2:
        if (open_app != 2 && (cval || cacc)) { *st = "Background"; *col = 0xAFC0C8; scat(info, "Holds a number"); }
        break;
    case 6:
        if (pt_dirty) { *st = "Unsaved drawing"; *col = 0xF2B84B; scat(info, pt_name[0] ? pt_name : "Untitled"); }
        else if (open_app != 6 && pt_ready && pt_ino) { *st = "Background"; *col = 0xAFC0C8; scat(info, pt_name); }
        break;
    case 7:
        if (open_app != 7 && sn_len && (sn_state == 1 || sn_state == 2)) { *st = "Paused game"; *col = 0xAFC0C8; u2s(n, (u32)sn_score, 1); scat(info, "Score "); scat(info, n); }
        break;
    case 3:
        if (open_app != 3 && tln > 2) { *st = "Background"; *col = 0xAFC0C8; u2s(n, (u32)tln, 1); scat(info, n); scat(info, " lines of history"); }
        break;
    }
    if (*st[0] == 'N') *can_end = 0;
}
static void tm_end(int i) {
    switch (i) {
    case 0: ex_go(0); ex_mode = 0; break;
    case 1: np_new(); np_mode = 0; break;
    case 2: cacc = cval = 0; cop = 0; cnew = 1; cerr = 0; break;
    case 3: tln = 0; term_init(); break;
    case 4: set_edit = 0; break;
    case 6: pt_init(); pt_mode = 0; break;
    case 7: sn_new(); break;
    }
}
static int tm_click(int rx, int ry) {               /* 1 = redraw, 2 = already redrawn */
    int i;
    for (i = 0; i < NAPPS; i++) {
        int y = 226 + i * 36;
        if (inrect(rx, ry, AW - 126, y, 100, 36)) {
            const char *st; char info[48]; u32 col; int can;
            tm_app_info(i, &st, info, &col, &can);
            if (!can) { tm_confirm = -1; return 1; }
            if (((i == 1 && np_dirty) || (i == 6 && pt_dirty)) && tm_confirm != i) { tm_confirm = i; return 1; }     /* unsaved work: ask once more */
            tm_confirm = -1; tm_end(i);
            if (open_app == i) { open_app = -1; dyn_redraw_ex(1, 0); return 2; }
            return 1;
        }
    }
    tm_confirm = -1;
    return 1;
}
static void app_taskmgr(void) {
    int cw = (AW - 32 - 24) / 3, x = ax + 16, y = ay + 56, i, k;
    char b[64], n[12], f[24]; const char *acc; u32 acol; char hs[16];
    u32 up = ms_now() / 1000u, tot = 0;
    /* three cards: load, memory, uptime */
    for (i = 0; i < 3; i++) rrect(x + i * (cw + 12), y, cw, 124, 14, 0xFFFFFF, 20);
    draw_text(F_UI, x + 18, y + 30, "System load", 0xAFC0C8, 235);
    u2s(n, (u32)tm_now, 1); b[0] = 0; scat(b, n); scat(b, "%");
    draw_text(F_BIG, x + 18, y + 72, b, 0xFFFFFF, 250);
    { int gx = x + 110, gy = y + 40, gw = cw - 128, gh = 62, bw = gw / TM_N; if (bw < 2) bw = 2;
      fill_rect(gx, gy + gh, bw * TM_N, 1, 0xFFFFFF, 50);
      for (k = 0; k < TM_N; k++) { int idx = tm_cnt - TM_N + k; if (idx >= 0) { int v = tm_cpu[idx % TM_N], bh = v * gh / 100; if (bh < 2) bh = 2; fill_rect(gx + k * bw, gy + gh - bh, bw - 1, bh, ui_acc, 230); } } }
    for (i = 0; i < 5; i++) tot += tm_mem_bytes(i);
    draw_text(F_UI, x + cw + 12 + 18, y + 30, "Memory in use", 0xAFC0C8, 235);
    fmt_size(f, tot); draw_text(F_BIG, x + cw + 12 + 18, y + 72, f, 0xFFFFFF, 250);
    draw_text(F_UI, x + cw + 12 + 18, y + 104, "set aside by Nexora", 0x8E99A2, 230);
    draw_text(F_UI, x + 2 * (cw + 12) + 18, y + 30, "Uptime", 0xAFC0C8, 235);
    b[0] = 0; if (up >= 3600) { u2s(n, up / 3600, 1); scat(b, n); scat(b, " h "); } u2s(n, (up / 60) % 60, 1); scat(b, n); scat(b, " min");
    draw_text(F_BIG, x + 2 * (cw + 12) + 18, y + 72, b, 0xFFFFFF, 250);
    hyper_sig(hs); acc_name(hs, &acc, &acol);
    text_fit(F_UI, x + 2 * (cw + 12) + 18, y + 104, acc, cw - 32, acol, 245);
    /* apps */
    draw_text(F_UI, x + 4, ay + 206, "Apps", 0xFFFFFF, 245);
    draw_text(F_UI, x + 250, ay + 206, "Status", 0x8E99A2, 235); draw_text(F_UI, x + 420, ay + 206, "Details", 0x8E99A2, 235);
    for (i = 0; i < NAPPS; i++) {
        int ry = ay + 226 + i * 36; const char *st; char info[48]; u32 col; int can;
        tm_app_info(i, &st, info, &col, &can);
        if (i & 1) rrect(x, ry, AW - 32, 34, 8, 0xFFFFFF, 6);
        app_icon(i, x + 26, ry + 17, 13);
        draw_text(F_UI, x + 54, ry + 24, APPN[i], 0xFFFFFF, 250);
        draw_text(F_UI, x + 250, ry + 24, st, col, 245);
        text_fit(F_UI, x + 420, ry + 24, info, 256, 0xAFC0C8, 235);
        fs_btn(ax + AW - 126, ry, 100, tm_confirm == i ? "Discard?" : "End task", can, can ? (tm_confirm == i ? 0xC8454D : 0) : 0);
    }
    /* details */
    rrect(x, ay + 524, AW - 32, 100, 14, 0xFFFFFF, 14);
    for (i = 0; i < 6; i++) {
        static const char *const LB[5] = { "Screen buffers", "Wallpapers", "Wallpaper previews", "Animation pictures", "File system cache" };
        int cx0 = x + 18 + (i % 2) * ((AW - 32) / 2), cy0 = ay + 550 + (i / 2) * 28;
        if (i < 5) { fmt_size(f, tm_mem_bytes(i)); draw_text(F_UI, cx0, cy0, LB[i], 0xAFC0C8, 235); text_r(F_UI, cx0 + (AW - 32) / 2 - 50, cy0, f, 0xFFFFFF, 245); }
        else if (fs_state == 1) { fmt_size(f, fs_free_bytes()); draw_text(F_UI, cx0, cy0, "Data disk free", 0xAFC0C8, 235); text_r(F_UI, cx0 + (AW - 32) / 2 - 50, cy0, f, 0x7CF29C, 245); }
        else { draw_text(F_UI, cx0, cy0, "Data disk", 0xAFC0C8, 235); text_r(F_UI, cx0 + (AW - 32) / 2 - 50, cy0, "not found", 0x8E99A2, 245); }
    }
}

static void draw_app(void) {
    static char wt[56]; const char *tt = APPN[open_app];
    if (open_app == 1) { wt[0] = 0; scat(wt, "Notepad - "); scat(wt, np_name[0] ? np_name : "Untitled"); if (np_dirty) scat(wt, " *"); tt = wt; }
    win_frame(ax, ay, AW, AH, tt, win_glass ? 238 : 256);
    switch (open_app) {
    case 0: app_explorer(); break;
    case 1: app_notepad(); break;
    case 2: app_calc(); break;
    case 3: app_terminal(); break;
    case 5: app_taskmgr(); break;
    case 6: app_paint(); break;
    case 7: app_snake(); break;
    default: app_settings(); break;
    }
}

/* ---- composing ---- */
static void draw_dyn_layers(void) {
    cv = BACK; ui_dark = 1; ui_acc = ACC1[accent];
    if (menu_open) draw_menu();
    draw_logo_btn();
    draw_taskbar();
    if (open_app >= 0) draw_app();
}
static void restore_desk(int x, int y, int w, int h) {   /* static desktop (SCR) -> BACK region */
    int x1 = x + w, y1 = y + h, j;
    if (x < 0) x = 0; if (y < 0) y = 0; if (x1 > W) x1 = W; if (y1 > H) y1 = H;
    if (x1 <= x) return;
    for (j = y; j < y1; j++) memcpy(BACK + j * W + x, SCR + j * W + x, (unsigned)(x1 - x) * 4);
}
static u32 arow[2048];
static void overlay_cursor_row(u32 *row, int rx, int y, int w) {        /* keep the pointer visible during animations */
    int cj = y - (my - 1), i;
    if (!cur_on || !cur_ready || cj < 0 || cj >= CUR_H) return;
    for (i = 0; i < w; i++) {
        int ci = rx + i - (mx - 1);
        if (ci >= 0 && ci < CUR_W) { u32 al = cur_a[cj * CUR_W + ci]; if (al) row[i] = mix(row[i], cur_g[cj * CUR_W + ci] * 0x010101u, al > 256 ? 256 : al); }
    }
}
/* animate one rectangle from the saved picture `from` (stride w) to the new picture in BACK */
static void anim_rect(const u32 *from, int rx, int ry, int w, int h, u32 t) {
    int i, j;
    for (j = 0; j < h; j++) {
        const u32 *fa = from + (u32)j * (u32)w, *fb_ = BACK + (u32)(ry + j) * (u32)W + (u32)rx;
        u32 k = 256 - t;
        for (i = 0; i < w; i++) { u32 p = fa[i], q = fb_[i]; arow[i] = ((((p & 0xFF00FF) * k + (q & 0xFF00FF) * t) >> 8) & 0xFF00FF) | ((((p & 0x00FF00) * k + (q & 0x00FF00) * t) >> 8) & 0x00FF00); }
        overlay_cursor_row(arow, rx, ry + j, w);
        put_row(ry + j, rx, arow, w);
    }
}
/* ---- Mac-style window animation: the window picture is scaled around its centre (or flies to / from the dock icon) and fades ---- */
static int anim_dock = -1;                          /* dock icon the window flies to / from; -1 = just pop in place */
static const u8 WINSET[14] = { 10, 8, 6, 5, 4, 3, 2, 2, 1, 1, 1, 0, 0, 0 };     /* rounded corner, in pixels */
static void win_anim_frame(const u32 *wi, int ww, int wh, int rx, int ry, int rw, int rh, int dx, int dy, int dw, int dh, u32 a) {
    int j, i;
    u32 sxs = ((u32)ww << 16) / (u32)dw, sys = ((u32)wh << 16) / (u32)dh;
    for (j = 0; j < rh; j++) {
        int y = ry + j;
        memcpy(arow, BACK + (u32)y * (u32)W + (u32)rx, (unsigned)rw * 4);
        if (y >= dy && y < dy + dh) {
            int sy = (int)(((u32)(y - dy) * sys) >> 16), inset = 0, x0 = dx < rx ? rx : dx, x1 = dx + dw > rx + rw ? rx + rw : dx + dw;
            const u32 *srow;
            if (sy >= wh) sy = wh - 1;
            srow = wi + (u32)sy * (u32)ww;
            if (sy < 14) inset = WINSET[sy]; else if (sy >= wh - 14) inset = WINSET[wh - 1 - sy];
            for (i = x0; i < x1; i++) {
                int sx = (int)(((u32)(i - dx) * sxs) >> 16);
                if (sx < inset || sx >= ww - inset) continue;
                arow[i - rx] = a >= 256 ? srow[sx] : mix(arow[i - rx], srow[sx], a);
            }
        }
        overlay_cursor_row(arow, rx, y, rw);
        put_row(y, rx, arow, rw);
    }
}
/* wi = picture of the window (ww x wh) shown at wx,wy.  BACK holds the scene around it.  opening: grow in, else shrink out. */
static void win_anim(const u32 *wi, int wx, int wy, int ww, int wh, int opening, int dock, u32 dur) {
    int rx = wx, ry = wy, rx1 = wx + ww, ry1 = wy + wh, wcx = wx + ww / 2, wcy = wy + wh / 2, dcx = wcx, dcy = wcy, j;
    u32 t0 = ms_now(), e;
    if (dock >= 0) {
        tb_icon(dock, &dcx, &dcy);
        if (dcx - 40 < rx) rx = dcx - 40; if (dcy - 40 < ry) ry = dcy - 40; if (dcx + 40 > rx1) rx1 = dcx + 40; if (dcy + 40 > ry1) ry1 = dcy + 40;
    }
    if (rx < 0) rx = 0; if (ry < 0) ry = 0; if (rx1 > W) rx1 = W; if (ry1 > H) ry1 = H;
    while ((e = ms_now() - t0) < dur) {
        u32 f0 = ms_now(), p = e * 256 / dur, u = 256 - p, g, a, sc; int cx, cy, dw, dh;
        if (dock >= 0) {
            u32 sm = (p * p * (768 - 2 * p)) >> 16;                      /* smoothstep */
            g = opening ? 256 - sm : sm;
            sc = 256 - ((226u * g) >> 8);
            cx = wcx + (dcx - wcx) * (int)g / 256; cy = wcy + (dcy - wcy) * (int)g / 256;
            a = 256 - ((200u * g) >> 8);
        } else {
            u32 eo = 256 - ((u * u * u) >> 16);                          /* ease-out cubic */
            g = opening ? 256 - eo : eo;
            sc = 256 - ((24u * g) >> 8);
            cx = wcx; cy = wcy; a = 256 - g;
        }
        dw = (int)(((u32)ww * sc) >> 8); dh = (int)(((u32)wh * sc) >> 8);
        if (dw < 1) dw = 1; if (dh < 1) dh = 1;
        win_anim_frame(wi, ww, wh, rx, ry, rx1 - rx, ry1 - ry, cx - dw / 2, cy - dh / 2, dw, dh, a);
        frame_wait(f0, 8);
    }
    if (opening) for (j = 0; j < wh; j++) memcpy(BACK + (u32)(wy + j) * (u32)W + (u32)wx, wi + (u32)j * (u32)ww, (unsigned)ww * 4);
    present(rx, ry, rx1 - rx, ry1 - ry);
}
static void dyn_redraw_ex(int anim_app, int anim_menu) {
    int mx_, my_, mw_, mh_, lx, ly, lw, lh, tx, ty, tw, th, ar_x = 0, ar_y = 0, ar_w = AW, ar_h = AH;
    u32 *sv_app = AN, *wimg = AN + 700000, *sv_menu = AN + 1400000, dur = 170u * ANM[anim_lvl] / 100; int j, wmode = 0, dock = anim_dock;
    anim_dock = -1;
    if (!dur) { anim_app = 0; anim_menu = 0; }
    menu_rect(&mx_, &my_, &mw_, &mh_); lb_rect(&lx, &ly, &lw, &lh); tb_rect(&tx, &ty, &tw, &th);
    mx_ -= 4; my_ -= 4; mw_ += 8; mh_ += 8;
    if (anim_app) {                                  /* remember how the window area looks now */
        if (open_app >= 0) { ar_x = ax; ar_y = ay; } else if (dr_w) { ar_x = dr_x; ar_y = dr_y; } else anim_app = 0;
        if (ar_x < 0 || ar_y < 0 || ar_x + ar_w > W || ar_y + ar_h > H) anim_app = 0;
        if (dr_w && (dr_w != ar_w || dr_h != ar_h)) anim_app = 0;      /* window changes size (Settings <-> other app): no fade, just redraw */
    }
    if (anim_app) wmode = open_app >= 0 ? (dr_w ? 1 : 2) : 3;        /* 1 cross-fade, 2 window opens, 3 window closes / minimizes */
    if (anim_menu && (mx_ < 0 || my_ < 0 || mx_ + mw_ > W || my_ + mh_ > H)) anim_menu = 0;
    if (anim_app)  for (j = 0; j < ar_h; j++) memcpy(sv_app + (u32)j * (u32)ar_w, BACK + (u32)(ar_y + j) * (u32)W + (u32)ar_x, (unsigned)ar_w * 4);
    if (anim_menu) for (j = 0; j < mh_; j++) memcpy(sv_menu + (u32)j * (u32)mw_, BACK + (u32)(my_ + j) * (u32)W + (u32)mx_, (unsigned)mw_ * 4);
    restore_desk(mx_, my_, mw_, mh_);
    restore_desk(lx, ly, lw, lh);
    restore_desk(tx - 4, ty - 4, tw + 8, th + 8);
    if (dr_w) restore_desk(dr_x, dr_y, dr_w, dr_h);
    if (open_app >= 0) restore_desk(ax, ay, AW, AH);
    draw_dyn_layers();
    if (!anim_menu) present(mx_, my_, mw_, mh_);
    present(lx, ly, lw, lh);
    present(tx - 4, ty - 4, tw + 8, th + 8);
    if (dr_w && !anim_app) present(dr_x, dr_y, dr_w, dr_h);
    if (open_app >= 0 && !anim_app) present(ax, ay, AW, AH);
    if (wmode >= 2) {                                /* window pop: the menu (if any) fades first, then the window scales */
        u32 wd = (dock >= 0 ? 320u : wmode == 2 ? 240u : 180u) * ANM[anim_lvl] / 100;
        if (anim_menu) {
            u32 t0 = ms_now(), e, md = 150u * ANM[anim_lvl] / 100;
            while ((e = ms_now() - t0) < md) { u32 f0 = ms_now(), u = 256 - e * 256 / md; anim_rect(sv_menu, mx_, my_, mw_, mh_, 256 - ((u * u) >> 8)); frame_wait(f0, 8); }
            present(mx_, my_, mw_, mh_); anim_menu = 0;
        }
        if (wmode == 2) {                            /* BACK has the finished window: keep it, show the old picture under it while it grows */
            for (j = 0; j < ar_h; j++) memcpy(wimg + (u32)j * (u32)ar_w, BACK + (u32)(ar_y + j) * (u32)W + (u32)ar_x, (unsigned)ar_w * 4);
            for (j = 0; j < ar_h; j++) memcpy(BACK + (u32)(ar_y + j) * (u32)W + (u32)ar_x, sv_app + (u32)j * (u32)ar_w, (unsigned)ar_w * 4);
            win_anim(wimg, ar_x, ar_y, ar_w, ar_h, 1, dock, wd);
        } else win_anim(sv_app, ar_x, ar_y, ar_w, ar_h, 0, dock, wd);
        anim_app = 0;
    }
    if (anim_app || anim_menu) {                     /* ease-out cross-fade, about 170 ms */
        u32 t0 = ms_now(), e;
        while ((e = ms_now() - t0) < dur) {
            u32 f0 = ms_now(), u = 256 - e * 256 / dur, t;
            t = 256 - ((u * u) >> 8);
            if (anim_app)  anim_rect(sv_app, ar_x, ar_y, ar_w, ar_h, t);
            if (anim_menu) anim_rect(sv_menu, mx_, my_, mw_, mh_, t);
            frame_wait(f0, 8);
        }
        if (anim_app)  present(ar_x, ar_y, ar_w, ar_h);
        if (anim_menu) present(mx_, my_, mw_, mh_);
    }
    if (open_app >= 0) { dr_x = ax; dr_y = ay; dr_w = AW; dr_h = AH; } else dr_w = 0;
    cursor_draw();
}
static void dyn_redraw(void) { dyn_redraw_ex(0, 0); }
/* redraw only some layers (1 menu, 2 logo button, 4 taskbar, 8 app window). Layers that overlap a redrawn one are redrawn too. */
static void layer_rect(int L, int *x, int *y, int *w, int *h) {
    switch (L) {
    case 0: menu_rect(x, y, w, h); *x -= 4; *y -= 4; *w += 8; *h += 8; break;
    case 1: lb_rect(x, y, w, h); break;
    case 2: tb_rect(x, y, w, h); *x -= 4; *y -= 4; *w += 8; *h += 8; break;
    default: *x = ax; *y = ay; *w = AW; *h = AH; break;
    }
}
static int rect_hit(int x1, int y1, int w1, int h1, int x2, int y2, int w2, int h2) { return x1 < x2 + w2 && x2 < x1 + w1 && y1 < y2 + h2 && y2 < y1 + h1; }
static int layer_on(int L) { return L == 0 ? menu_open : L == 3 ? open_app >= 0 : 1; }
static void dyn_redraw_part(int parts) {
    u32 rd0 = ms_now();
    int dirty = parts & 7, L, M, changed = 1, x, y, w, h, x2, y2, w2, h2;
    if ((parts & 8) && open_app >= 0) dirty |= 8;
    if ((parts & 8) && dr_w) {                       /* the window moved: whatever was under its old place must be redrawn too */
        for (M = 0; M < 4; M++) { layer_rect(M, &x, &y, &w, &h); if (layer_on(M) && rect_hit(dr_x, dr_y, AW, AH, x, y, w, h)) dirty |= 1 << M; }
    }
    while (changed) {
        changed = 0;
        for (L = 0; L < 4; L++) if (dirty & (1 << L)) {
            layer_rect(L, &x, &y, &w, &h);
            for (M = 0; M < 4; M++) if (!(dirty & (1 << M)) && layer_on(M)) {
                layer_rect(M, &x2, &y2, &w2, &h2);
                if (rect_hit(x, y, w, h, x2, y2, w2, h2)) { dirty |= 1 << M; changed = 1; }
            }
        }
    }
    cv = BACK; ui_dark = 1; ui_acc = ACC1[accent];
    if ((parts & 8) && dr_w) restore_desk(dr_x, dr_y, dr_w, dr_h);
    for (L = 0; L < 4; L++) if (dirty & (1 << L)) { layer_rect(L, &x, &y, &w, &h); restore_desk(x, y, w, h); }
    if ((dirty & 1) && menu_open) draw_menu();
    if (dirty & 2) draw_logo_btn();
    if (dirty & 4) draw_taskbar();
    if ((dirty & 8) && open_app >= 0) draw_app();
    if ((parts & 8) && dr_w) present(dr_x, dr_y, dr_w, dr_h);
    for (L = 0; L < 4; L++) if (dirty & (1 << L)) { layer_rect(L, &x, &y, &w, &h); present(x, y, w, h); }
    if (open_app >= 0) { dr_x = ax; dr_y = ay; dr_w = AW; dr_h = AH; } else dr_w = 0;
    pf_redraw = ms_now() - rd0;
    cursor_draw();
}
static void scene_full(void) {
    memcpy(BACK, SCR, (unsigned)W * H * 4);
    draw_dyn_layers();
    present(0, 0, W, H);
    if (open_app >= 0) { dr_x = ax; dr_y = ay; dr_w = AW; dr_h = AH; } else dr_w = 0;
    cursor_draw();
}
static void refresh_all(void) { build_desk(); memcpy(SCR, BACK, (unsigned)W * H * 4); scene_full(); }

/* ---- actions ---- */
static void launch(int i) {
    int first = open_app < 0;
    aw_ = i == 4 ? 1000 : (i < 2 || i == 6) ? 900 : i == 5 ? 860 : 780; ah_ = i == 4 ? 680 : (i < 2 || i == 6) ? 620 : i == 5 ? 640 : i == 7 ? 560 : 520;
    if (i == 6 && !pt_ready) pt_init();
    if (i == 7) { if (!sn_len) sn_new(); if (sn_state == 1) sn_state = 2; }
    if (i == 0 && fs_state == 1) ex_load();
    if (first) { ax = (W - AW) / 2; ay = i == 4 ? 80 : 110; }
    if (ax + AW > W) ax = W - AW; if (ax < 0) ax = 0;
    if (ay + AH > H - 8) ay = H - AH - 8; if (ay < 52) ay = 52;
    { int mo = menu_open; open_app = i; menu_open = 0; sfocus = 0; sn = 0; sbuf[0] = 0; dyn_redraw_ex(1, mo); }
}
static void show_desktop(void) { int mo = menu_open; open_app = -1; menu_open = 0; sfocus = 0; dyn_redraw_ex(1, mo); }
static int search_match(void) {
    int i, k;
    if (!sn) return -1;
    for (i = 0; i < NAPPS; i++) { k = 0; while (k < sn && lc(APPN[i][k]) == lc(sbuf[k])) k++; if (k == sn) return i; }
    for (i = 0; i < NAPPS; i++) { const char *a = APPN[i]; int s; for (s = 0; a[s]; s++) { k = 0; while (k < sn && a[s + k] && lc(a[s + k]) == lc(sbuf[k])) k++; if (k == sn) return i; } }
    if (sn >= 4 && lc(sbuf[0]) == 'f' && lc(sbuf[1]) == 'i' && lc(sbuf[2]) == 'l' && lc(sbuf[3]) == 'e') return 0;
    return -1;
}
static void app_click(int rx, int ry) {
    if (open_app == 2) {
        int gx = (AW - (4 * CBW + 3 * CBG)) / 2, gy = 150, c = (rx - gx) / (CBW + CBG), r = (ry - gy) / (CBH + CBG);
        if (rx >= gx && ry >= gy && c < 4 && r < 4 && (rx - gx) % (CBW + CBG) < CBW && (ry - gy) % (CBH + CBG) < CBH) { calc_key(CB[r][c]); dyn_redraw(); }
    } else if (open_app == 4) {
        settings_click(rx, ry);
    } else if (open_app == 0) {
        if (ex_click(rx, ry) != 2) dyn_redraw();
    } else if (open_app == 1) {
        if (np_click(rx, ry) != 2) dyn_redraw();
    } else if (open_app == 5) {
        if (tm_click(rx, ry) != 2) dyn_redraw();
    } else if (open_app == 6) {
        if (pt_click(rx, ry) != 2) dyn_redraw();
    }
}
static void desk_click(int px, int py) {
    int i, cx, cy, r;
    if (open_app >= 0 && inrect(px, py, ax, ay, AW, AH)) {
        sfocus = 0;
        if (py < ay + 44) {
            if (px >= ax + AW - 40) { open_app = -1; dyn_redraw_ex(1, 0); }
            else if (px >= ax + AW - 72) { }
            else if (px >= ax + AW - 104) { anim_dock = open_app < NAPPS ? open_app : -1; open_app = -1; dyn_redraw_ex(1, 0); }
            else { drag = 1; dgx = px - ax; dgy = py - ay; }
        } else app_click(px - ax, py - ay);
        return;
    }
    i = tb_hit(px, py);
    if (i >= 0) {
        if (i < NAPPS) { if (open_app < 0) anim_dock = i; launch(i); }
        else if (i == TB_DESK) { if (open_app >= 0 && open_app < NAPPS) anim_dock = open_app; show_desktop(); }
        else if (i == 6) { sfocus = 1; menu_open = 0; dyn_redraw(); }
        else if (i == 8) { show_w ^= 1; st_dirty = 1; refresh_all(); }
        else if (i == 9) { clock24 ^= 1; st_dirty = 1; refresh_all(); }
        else if (i == 10 || i == 11) {
            int sx, sy, v; tb_sld(i - 10, &sx, &sy);
            v = ((px - sx) * 4 + 49) / 98; if (px < sx) v = 0; if (v > 4) v = 4;
            st_dirty = 1;
            if (i == 10) { mspeed = v; dyn_redraw(); } else { glass_lvl = v; refresh_all(); }
        }
        return;
    }
    lb_geom(&cx, &cy, &r);
    if ((px - cx) * (px - cx) + (py - cy) * (py - cy) <= r * r) { menu_open ^= 1; sfocus = 0; dyn_redraw_ex(0, 1); return; }
    if (menu_open) {
        int x, y, w, h; menu_rect(&x, &y, &w, &h);
        for (i = 0; i < NAPPS; i++) if (inrect(px, py, x + 8, y + 12 + i * 64, w - 16, 56)) { launch(i); return; }
        menu_open = 0; sfocus = 0; dyn_redraw_ex(0, 1); return;
    }
    if (sfocus) { sfocus = 0; dyn_redraw(); }
}
static int pend;                                    /* a redraw is waiting (hover / drag) */
static u32 ldm;
static int pend_parts, hov_calc = -1;
static void on_move(void) {
    int nm = -1, nt = tb_hit(mx, my), i, parts = 0;
    if (menu_open) { int x, y, w, h; menu_rect(&x, &y, &w, &h); for (i = 0; i < NAPPS; i++) if (inrect(mx, my, x + 8, y + 12 + i * 64, w - 16, 56)) nm = i; }
    if (open_app >= 0 && inrect(mx, my, ax, ay, AW, AH)) { nm = -1; nt = -1; }
    if (nm != hov_menu) { hov_menu = nm; parts |= 1; }
    if (nt != hov_tb)   { hov_tb = nt;   parts |= 4; }
    if (drag) {
        int nx = mx - dgx, ny = my - dgy;
        if (nx < 0) nx = 0; if (nx > W - AW) nx = W - AW; if (ny < 52) ny = 52; if (ny > H - AH - 8) ny = H - AH - 8;
        if (nx != ax || ny != ay) { ax = nx; ay = ny; parts |= 8; }
    }
    {   /* calculator: only redraw when the button under the pointer changes */
        int nc = -1;
        if (open_app == 2 && inrect(mx, my, ax, ay, AW, AH)) {
            int gx = ax + (AW - (4 * CBW + 3 * CBG)) / 2, gy = ay + 150, c = (mx - gx) / (CBW + CBG), r = (my - gy) / (CBH + CBG);
            if (mx >= gx && my >= gy && c < 4 && r < 4 && (mx - gx) % (CBW + CBG) < CBW && (my - gy) % (CBH + CBG) < CBH) nc = r * 4 + c;
        }
        if (nc != hov_calc) { hov_calc = nc; if (open_app == 2) parts |= 8; }
    }
    if (pt_down && open_app == 6 && (mbtn & 1)) pt_move();
    if (parts) { pend = 1; pend_parts |= parts; }
}
/* ---- F3: performance overlay (frame times + accelerator) ---- */
static int perf_on, pf_mv;
static u32 pf_last, pf_max, pf_next;
static void perf_draw(void) {
    char b[100], n[12], h[16]; int x = 420, y = 6, w = 800, hh = 36;
    restore_desk(x, y, w, hh);
    if (perf_on) {
        const char *acc;
        hyper_sig(h);
        acc = starts(h, "KVMK") ? "KVM (hardware speed)" : starts(h, "TCGT") ? "TCG (SLOW software mode)" : starts(h, "none") ? "unknown (no hypervisor flag)" : h;
        b[0] = 0; scat(b, acc);
        scat(b, " | loop max "); u2s(n, pf_max, 1); scat(b, n);
        scat(b, " ms | redraw "); u2s(n, pf_redraw, 1); scat(b, n);
        scat(b, " ms | mouse "); u2s(n, (u32)pf_mv, 1); scat(b, n); scat(b, "/s");
        rrect(x, y, w, hh, 12, 0x000000, 170);
        draw_text(F_UI, x + 14, y + 25, b, starts(h, "TCGT") ? 0xFF8A80 : 0x7CF29C, 250);
    }
    present(x, y, w, hh);
    cursor_draw();
}
/* returns 1 when the user asked to lock the screen */
static int desk_key(int c) {
    if (c == 0x103) { perf_on ^= 1; pf_max = 0; pf_mv = 0; pf_next = ms_now() + 1000; perf_draw(); return 0; }
    if (open_app == 4 && set_edit) {                 /* typing in Settings (name / password) */
        if (c == 27) { set_edit = 0; set_msg = ""; }
        else if (c == 10) settings_commit();
        else if (c == 8) { if (edn) edbuf[--edn] = 0; }
        else if (c >= 32 && c < 127 && edn < 20) { edbuf[edn++] = (char)c; edbuf[edn] = 0; }
        dyn_redraw(); return 0;
    }
    if (open_app == 0 && ex_mode) { ex_edit_key(c); dyn_redraw(); return 0; }
    if (open_app == 6 && pt_mode) { pt_edit_key(c); dyn_redraw(); return 0; }
    if (open_app == 1 && np_mode) { np_edit_key(c); dyn_redraw(); return 0; }
    if (c == 27) {
        { int aa = 0, am = 0;
          if (sfocus) { sfocus = 0; sn = 0; sbuf[0] = 0; }
          else if (open_app >= 0) { open_app = -1; aa = 1; }
          else if (menu_open) { menu_open = 0; am = 1; }
          dyn_redraw_ex(aa, am); }
        return 0;
    }
    if (sfocus) {
        if (c == 10) { int m = search_match(); if (m >= 0) { launch(m); return 0; } }
        else if (c == 8) { if (sn) sbuf[--sn] = 0; }
        else if (c >= 32 && c < 127 && sn < 22) { sbuf[sn++] = (char)c; sbuf[sn] = 0; }
        dyn_redraw(); return 0;
    }
    if (open_app == 0) { int r = ex_key(c); if (r == 1) dyn_redraw(); return 0; }
    if (open_app == 1) { int r = np_key(c); if (r == 1) dyn_redraw(); return 0; }
    if (open_app == 6) { if (pt_key(c)) dyn_redraw(); return 0; }
    if (open_app == 7) { if (sn_key(c)) dyn_redraw(); return 0; }
    if (open_app == 3) {
        if (c == 10) term_exec();
        else if (c == 8) { if (tinn) tin[--tinn] = 0; }
        else if (c >= 32 && c < 127 && tinn < 60) { tin[tinn++] = (char)c; tin[tinn] = 0; }
        else return 0;
        if (want_lock) return 1;
        dyn_redraw(); return 0;
    }
    if (open_app == 2) {
        if (c >= '0' && c <= '9') calc_key(c);
        else if (c == '+' || c == '-' || c == '*' || c == '/') calc_key(c);
        else if (c == 10 || c == '=') calc_key('=');
        else if (c == 'c' || c == 'C') calc_key('C');
        else if (c == 8) calc_key('<');
        else return 0;
        dyn_redraw(); return 0;
    }
    if (c == 'l' || c == 'L') return 1;
    if (c == 9 || c == '/') { sfocus = 1; menu_open = 0; dyn_redraw(); }
    return 0;
}

static void desktop_screen(void) {
    u32 tc = 0; int lastm = -1, k;
    memcpy(SCR, BACK, (unsigned)W * H * 4);                  /* old frame for the crossfade */
    WALL = wp_wall();
    open_app = -1; menu_open = 1; sfocus = 0; drag = 0; sn = 0; sbuf[0] = 0; dr_w = 0; hov_menu = hov_tb = -1; want_lock = 0;
    if (!tln) term_init();
    build_desk(); draw_dyn_layers();
    crossfade(380);
    refresh_all();                                           /* SCR = clean desktop, then draw layers */
    kb_shift = 0; kb_ext = 0; kb_ctrl = 0; cur_on = 0; mouse_reset();
    mx = W / 2; my = H / 2; cursor_draw();
    SNAP("desk0");
    pf_last = ms_now(); last_input = pf_last; tm_t0 = pf_last; tm_idle = 0; tm_confirm = -1;
    for (;;) {
        { u32 now = ms_now(), dt = now - pf_last; pf_last = now; if (dt > pf_max) pf_max = dt; }   /* longest loop = biggest stutter */
        mouse_drain();                                       /* take ALL waiting mouse bytes first */
        for (k = 0; k < 6; k++) {
            int c = key_char();
            if (c) { last_input = ms_now(); if (desk_key(c)) return; break; }
        }
        if (want_lock) { want_lock = 0; return; }
        if (drag && !(mbtn & 1)) drag = 0;
        if (pt_down && !(mbtn & 1)) pt_down = 0;
        if (open_app == 7 && sn_state == 1 && ms_now() >= sn_t) { sn_step(); sn_t = ms_now() + sn_delay(); dyn_redraw(); }
        if (mx != cur_x || my != cur_y) { on_move(); cursor_update(); pf_mv++; last_input = ms_now(); }
        if (mclick) { mclick = 0; last_input = ms_now(); desk_click(mx, my); SNAP("click"); }
        if (autolock_lvl && ms_now() - last_input > (u32)ALK[autolock_lvl] * 60000u) return;      /* idle -> lock */
        if (autooff_lvl && ms_now() - last_input > (u32)ALO[autooff_lvl] * 60000u) power_off();
        if (perf_on && ms_now() >= pf_next) { pf_next = ms_now() + 1000; perf_draw(); pf_max = 0; pf_mv = 0; }
        if (st_dirty && !(mbtn & 1)) { st_dirty = 0; settings_save(); }
        if (pend && ms_now() - ldm >= 16) { int p = pend_parts; pend = 0; pend_parts = 0; ldm = ms_now(); dyn_redraw_part(p); }   /* only the part that changed */
        if (want_lock) { want_lock = 0; return; }
        if (ms_now() - tc > 400) {
            struct tm_ t; tc = ms_now(); rtc_time(&t);
            if (lastm >= 0 && t.m != lastm) refresh_all();
            lastm = t.m;
        }
        if (!pend && !(mbtn & 1) && ms_now() - last_input > 150) idle_build(2);
        { u32 t = ms_now(); plat_wait(1); tm_idle += ms_now() - t; }
        tm_tick();
    }
}

/* ======================================================================
 *  entry point (called from kernel_entry.S)
 * ====================================================================== */
void kmain(void) {
    plat_init();
    boot_sequence();
    for (;;) {
        lock_screen();
        desktop_screen();
    }
}
