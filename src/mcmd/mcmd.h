/* mcmd.h - MCMD, the DOS environment (package mcmd, RP2350 and PC build).
 *
 * An 8086/80186 PC: the CPU (cpu.c), guest memory with its RAM in the
 * PicoCalc's PSRAM behind an SRAM cache (mem.c, psram.c), a BIOS written
 * in C (bios.c), CGA text and graphics on the 320x320 panel (video.c) and
 * a C: drive that is a FAT16 disk made on the fly from an SD folder
 * (vdisk.c). mcmd.c is the `mcmd` command and the run loop.
 *
 * Nothing here is used by the shell or the VM; the module only runs while
 * `mcmd` does and gives all its memory back when it returns.
 */
#ifndef MCMD_H
#define MCMD_H

#include <stdint.h>

#ifndef MCMD_ENABLED
#define MCMD_ENABLED 0
#endif

#define MCMD_VERSION "1.0"
#define MCMD_PKG     "/pkg/mcmd"
#define MCMD_CFG     "/bin/settings/mcmd.cfg"
#define MCMD_KEYMAP  "/bin/settings/mcmd.keys"

/* ---- settings (mcmd.c) ---- */
typedef struct {
    int psram_kb;           /* guest RAM: 128..512 */
    int cache_kb;           /* SRAM cache of PSRAM lines, 0 = off */
    char folder[128];       /* the SD folder that is C: */
    int wide;               /* 80-column text: 0 = narrow 4px font, 1 = panning 40-column window */
    int speed;              /* 0 = full speed, else kHz to hold to (4770 ...) */
    int xms;                /* XMS memory for FreeCOM's swapping, KB (0 = none) */
} McmdCfg;
extern McmdCfg mc_cfg;
void mcmd_load_cfg(void);

/* ---- PSRAM (psram.c) ---- */
int      psram_init(char *err, int cap);   /* 1 if a chip answered */
uint32_t psram_size(void);                 /* bytes */
uint32_t psram_id(void);                   /* the read-ID bytes, 0 if none */
void     psram_read(uint32_t addr, void *buf, int n);
void     psram_write(uint32_t addr, const void *buf, int n);
void     psram_done(void);
int      psram_test(uint32_t from, uint32_t len, char *msg, int cap);  /* 1 = good */
const char *psram_kind(void);              /* "APS6404L (PIO, SPI)" / "simulated" */

/* ---- guest memory (mem.c) ---- */
#define MEM_VRAM  0xB8000u
#define MEM_ROM   0xF0000u
extern uint32_t gmem_ram;                   /* bytes of conventional RAM */
#define MEM_VRAM_SIZE 0x4000
#define MEM_ROM_SIZE  0x1000
extern uint8_t *gmem_vram;                  /* CGA, B8000-BBFFF (malloc'd while running) */
extern uint8_t *gmem_rom;                   /* F0000-F0FFF: the BIOS stubs */
extern uint32_t gmem_xms_base, gmem_xms_size; /* XMS blocks: PSRAM after the RAM */
extern uint32_t gmem_meta_base;             /* the disk tables: PSRAM after that */
int      gmem_init(uint32_t ram, int cache_kb, char *err, int cap);
void     gmem_done(void);
uint8_t  gmem_rb(uint32_t a);
void     gmem_wb(uint32_t a, uint8_t v);
uint16_t gmem_rw(uint32_t a);
void     gmem_ww(uint32_t a, uint16_t v);
void     gmem_read(uint32_t a, void *buf, int n);
void     gmem_write(uint32_t a, const void *buf, int n);
void     gmem_flush(void);
extern uint32_t gmem_hits, gmem_misses;
extern int      gmem_vram_dirty;

/* ---- CPU (cpu.c) ---- */
enum { AX, CX, DX, BX, SP, BP, SI, DI };
enum { ES, CS, SS, DS };
enum { F_CF = 1, F_PF = 4, F_AF = 0x10, F_ZF = 0x40, F_SF = 0x80, F_TF = 0x100,
       F_IF = 0x200, F_DF = 0x400, F_OF = 0x800 };
typedef struct {
    uint16_t r[8], s[4], ip, flags;
    int halted;
    uint32_t icount;
} Cpu;
extern Cpu cpu;
void cpu_reset(void);
void cpu_run(int n);                       /* up to n instructions */
void cpu_irq(int vec);                     /* take an interrupt now (IF already checked) */
void cpu_push(uint16_t v);
uint16_t cpu_pop(void);
#define AL_ (cpu.r[AX] & 0xFF)
#define AH_ (cpu.r[AX] >> 8)
#define SETLO(i, v) (cpu.r[i] = (uint16_t)((cpu.r[i] & 0xFF00) | ((v) & 0xFF)))
#define SETHI(i, v) (cpu.r[i] = (uint16_t)((cpu.r[i] & 0x00FF) | (((v) & 0xFF) << 8)))

/* ---- the PC around it (bios.c) ---- */
void     bios_init(void);
void     bios_trap(int n);                 /* from the 0F FF nn stubs */
uint8_t  port_in(uint16_t port);
void     port_out(uint16_t port, uint8_t v);
void     bios_tick(void);                  /* timing: IRQ 0 when due */
void     bios_poll(void);                  /* the timer and the keyboard controller */
int      bios_mode(void);                  /* the video mode */
int      bios_irq_pending(void);           /* vector, or -1 */
void     bios_key(int scan, int ascii);    /* a key press from the PicoCalc */
int      bios_key_room(void);              /* key presses that still fit */
int      bios_boot(char *err, int cap);    /* load the kernel; 0 = ok */
extern volatile int mc_quit;               /* set by MCMD EXIT and Ctrl+Esc */
extern int mc_keys_waiting;
extern int mc_idle_polls;                  /* DOS is polling for a key that is not there */

/* ---- display (video.c) ---- */
void video_init(void);
void video_mode(int mode);                 /* after INT 10h AH=0 */
void video_refresh(int force);
void video_pan(int dir);
int  video_cols(void);
void video_text_dump(char *out, int cap);  /* the text screen, for tests */
void video_done(void);

/* ---- the C: drive (vdisk.c) ---- */
int      vdisk_mount(const char *folder, char *err, int cap);
void     vdisk_unmount(void);
int      vdisk_sync(char *msg, int cap);   /* write DOS's changes to the folder */
uint32_t vdisk_sectors(void);
int      vdisk_read(uint32_t lba, int count, uint32_t addr);   /* to guest memory; 0 = ok */
int      vdisk_write(uint32_t lba, int count, uint32_t addr);
void     vdisk_info(char *out, int cap);
uint32_t vdisk_meta_bytes(void);

/* the shell command (mcmd.c) */
int c_mcmd(int argc, char **argv);
void mcmd_status(void (*out)(const char *line, void *ctx), void *ctx);
int  mcmd_info(const char *key, char *out, int cap);   /* live rows in settings */
int  mcmd_action(const char *key, char *msg, int cap); /* buttons in settings */

#endif
