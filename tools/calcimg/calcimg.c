/* calcimg.c - CalcIDE Image Editor for Windows.
 *
 * Create FAT disk images (.img, 32 MB to 2 GB) and edit what is inside
 * them: browse folders, add files and folders (menu, or drag them in from
 * Explorer), extract, rename, delete, make folders, and set the volume
 * label. The images work with CalcIDE's `mount IMAGE.img D:`, with
 * `calcide --image`, on a real SD card written with any imaging tool, and
 * in PicoCalcEmu.
 *
 * Built with mingw-w64 (see the Makefile target `win`); FatFs does the
 * file system work, configured for UTF-16 names (tools/calcimg/ffconf.h).
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>
#include "ff.h"
#include "diskio.h"

#define APP_NAME L"CalcIDE Image Editor"
#define APP_VER  L"1.0"
#define MIN_MB 32
#define MAX_MB 2048
#define SECTOR 512

/* ------------------------------------------------------------------ */
/* the image file as FatFs drive 0                                     */
/* ------------------------------------------------------------------ */

static HANDLE img = INVALID_HANDLE_VALUE;
static DWORD img_sectors;
static int img_ro;

DSTATUS disk_status(BYTE pdrv) { return (pdrv == 0 && img != INVALID_HANDLE_VALUE) ? (img_ro ? STA_PROTECT : 0) : STA_NOINIT; }
DSTATUS disk_initialize(BYTE pdrv) { return disk_status(pdrv); }

static int img_seek(LBA_t sector)
{
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)sector * SECTOR;
    return SetFilePointerEx(img, li, 0, FILE_BEGIN);
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    DWORD got;
    if (pdrv || img == INVALID_HANDLE_VALUE) return RES_NOTRDY;
    if (sector + count > img_sectors) return RES_PARERR;
    if (!img_seek(sector) || !ReadFile(img, buff, count * SECTOR, &got, 0) || got != count * SECTOR) return RES_ERROR;
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    DWORD put;
    if (pdrv || img == INVALID_HANDLE_VALUE) return RES_NOTRDY;
    if (img_ro) return RES_WRPRT;
    if (sector + count > img_sectors) return RES_PARERR;
    if (!img_seek(sector) || !WriteFile(img, buff, count * SECTOR, &put, 0) || put != count * SECTOR) return RES_ERROR;
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (pdrv || img == INVALID_HANDLE_VALUE) return RES_NOTRDY;
    switch (cmd) {
    case CTRL_SYNC: FlushFileBuffers(img); return RES_OK;
    case GET_SECTOR_COUNT: *(LBA_t *)buff = img_sectors; return RES_OK;
    case GET_SECTOR_SIZE: *(WORD *)buff = SECTOR; return RES_OK;
    case GET_BLOCK_SIZE: *(DWORD *)buff = 1; return RES_OK;
    default: return RES_PARERR;
    }
}

DWORD get_fattime(void)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    return ((DWORD)(t.wYear - 1980) << 25) | ((DWORD)t.wMonth << 21) | ((DWORD)t.wDay << 16) |
           ((DWORD)t.wHour << 11) | ((DWORD)t.wMinute << 5) | ((DWORD)t.wSecond >> 1);
}

/* ------------------------------------------------------------------ */
/* state                                                               */
/* ------------------------------------------------------------------ */

static HINSTANCE hinst;
static HWND hwnd, hlist, hpath, hstatus, hbtn[9];
static FATFS fs;
static int mounted;
static WCHAR img_path[MAX_PATH];
static WCHAR cwd[1024] = L"/";       /* folder shown, inside the image */
static HFONT ui_font;

enum {
    ID_NEW = 100, ID_OPEN, ID_OPENRO, ID_CLOSE, ID_EXIT,
    ID_ADDFILES, ID_ADDFOLDER, ID_EXTRACT, ID_MKDIR, ID_RENAME, ID_DELETE, ID_UP, ID_REFRESH,
    ID_LABEL, ID_PROPS, ID_ABOUT, ID_SELALL,
    ID_LIST = 200, ID_PATH, ID_STATUS
};

static const WCHAR *fr_text(FRESULT r)
{
    switch (r) {
    case FR_OK: return L"OK";
    case FR_DISK_ERR: return L"disk error (is the image file damaged or locked?)";
    case FR_NOT_READY: return L"no image is open";
    case FR_NO_FILE: return L"file not found";
    case FR_NO_PATH: return L"folder not found";
    case FR_INVALID_NAME: return L"that name is not allowed on a FAT disk";
    case FR_DENIED: return L"access denied: the image is full, or the folder is not empty";
    case FR_EXIST: return L"something with that name already exists";
    case FR_WRITE_PROTECTED: return L"the image is open read-only";
    case FR_NO_FILESYSTEM: return L"no FAT file system was found in the image";
    case FR_MKFS_ABORTED: return L"could not format: the size does not suit that file system";
    case FR_NOT_ENOUGH_CORE: return L"out of memory";
    case FR_TOO_MANY_OPEN_FILES: return L"too many open files";
    default: return L"file system error";
    }
}

static int quiet;   /* command-line mode: text goes to the console */

static void msg(UINT icon, const WCHAR *fmt, ...)
{
    WCHAR b[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(b, 1023, fmt, ap);
    b[1023] = 0;
    va_end(ap);
    if (quiet) { fwprintf(stderr, L"%ls\n", b); return; }
    MessageBoxW(hwnd, b, APP_NAME, icon | MB_OK);
}

static void join(WCHAR *out, size_t cap, const WCHAR *dir, const WCHAR *name)
{
    if (!wcscmp(dir, L"/")) _snwprintf(out, cap, L"/%s", name);
    else _snwprintf(out, cap, L"%s/%s", dir, name);
    out[cap - 1] = 0;
}

static const WCHAR *fs_name(void)
{
    switch (fs.fs_type) {
    case FS_FAT12: return L"FAT12";
    case FS_FAT16: return L"FAT16";
    case FS_FAT32: return L"FAT32";
    case FS_EXFAT: return L"exFAT";
    default: return L"?";
    }
}

static void fmt_size(ULONGLONG n, WCHAR *out, int cap)
{
    if (n < 1024) _snwprintf(out, cap, L"%llu bytes", n);
    else if (n < 1024 * 1024) _snwprintf(out, cap, L"%.1f KB", n / 1024.0);
    else if (n < 1024ull * 1024 * 1024) _snwprintf(out, cap, L"%.1f MB", n / 1048576.0);
    else _snwprintf(out, cap, L"%.2f GB", n / 1073741824.0);
}

/* ------------------------------------------------------------------ */
/* the window contents                                                 */
/* ------------------------------------------------------------------ */

static void update_status(void)
{
    WCHAR b[512], t[32], f[32], lab[24] = L"";
    DWORD fre;
    FATFS *pfs;
    if (quiet) return;
    if (!mounted) {
        SetWindowTextW(hstatus, L" No image open - File > New Image or Open Image, or drop a .img file here");
        SetWindowTextW(hwnd, APP_NAME);
        return;
    }
    if (f_getfree(L"", &fre, &pfs) == FR_OK) {
        fmt_size((ULONGLONG)(pfs->n_fatent - 2) * pfs->csize * SECTOR, t, 32);
        fmt_size((ULONGLONG)fre * pfs->csize * SECTOR, f, 32);
    } else { wcscpy(t, L"?"); wcscpy(f, L"?"); }
    f_getlabel(L"", lab, 0);
    _snwprintf(b, 511, L" %s   %s   label: %s   size: %s   free: %s%s", wcsrchr(img_path, L'\\') ? wcsrchr(img_path, L'\\') + 1 : img_path,
               fs_name(), lab[0] ? lab : L"(none)", t, f, img_ro ? L"   READ-ONLY" : L"");
    b[511] = 0;
    SetWindowTextW(hstatus, b);
    _snwprintf(b, 511, L"%s - %s", wcsrchr(img_path, L'\\') ? wcsrchr(img_path, L'\\') + 1 : img_path, APP_NAME);
    SetWindowTextW(hwnd, b);
}

static void enable_ui(void)
{
    HMENU m = GetMenu(hwnd);
    int on = mounted, w = mounted && !img_ro, i;
    static const int rw[] = {ID_ADDFILES, ID_ADDFOLDER, ID_MKDIR, ID_RENAME, ID_DELETE, ID_LABEL};
    static const int any[] = {ID_CLOSE, ID_EXTRACT, ID_UP, ID_REFRESH, ID_PROPS, ID_SELALL};
    for (i = 0; i < 6; i++) EnableMenuItem(m, rw[i], w ? MF_ENABLED : MF_GRAYED);
    for (i = 0; i < 6; i++) EnableMenuItem(m, any[i], on ? MF_ENABLED : MF_GRAYED);
    for (i = 0; i < 9; i++) {
        int id = GetDlgCtrlID(hbtn[i]);
        int en = (id == ID_NEW || id == ID_OPEN) ? 1 : (id == ID_ADDFILES || id == ID_ADDFOLDER || id == ID_MKDIR || id == ID_DELETE) ? w : on;
        EnableWindow(hbtn[i], en);
    }
    DrawMenuBar(hwnd);
}

static void refresh(void)
{
    DIR d;
    FILINFO fi;
    LVITEMW it;
    int row = 0;
    WCHAR b[64];
    if (quiet) return;
    SendMessageW(hlist, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(hlist);
    SetWindowTextW(hpath, mounted ? cwd : L"");
    if (mounted && f_opendir(&d, cwd) == FR_OK) {
        int pass;
        if (wcscmp(cwd, L"/")) {
            memset(&it, 0, sizeof it);
            it.mask = LVIF_TEXT | LVIF_PARAM;
            it.iItem = row++;
            it.pszText = L"..";
            it.lParam = 2;
            ListView_InsertItem(hlist, &it);
            ListView_SetItemText(hlist, 0, 2, L"Parent folder");
        }
        /* folders first, then files */
        for (pass = 0; pass < 2; pass++) {
            f_rewinddir(&d);
            while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
                int isdir = (fi.fattrib & AM_DIR) != 0;
                if (isdir != (pass == 0)) continue;
                memset(&it, 0, sizeof it);
                it.mask = LVIF_TEXT | LVIF_PARAM;
                it.iItem = row;
                it.pszText = fi.fname;
                it.lParam = isdir;
                ListView_InsertItem(hlist, &it);
                if (!isdir) { fmt_size(fi.fsize, b, 64); ListView_SetItemText(hlist, row, 1, b); }
                ListView_SetItemText(hlist, row, 2, isdir ? L"Folder" : L"File");
                _snwprintf(b, 63, L"%04u-%02u-%02u %02u:%02u", (fi.fdate >> 9) + 1980, (fi.fdate >> 5) & 15, fi.fdate & 31,
                           fi.ftime >> 11, (fi.ftime >> 5) & 63);
                ListView_SetItemText(hlist, row, 3, b);
                row++;
            }
        }
        f_closedir(&d);
    }
    SendMessageW(hlist, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hlist, 0, TRUE);
    update_status();
    enable_ui();
}

/* ------------------------------------------------------------------ */
/* opening and creating images                                         */
/* ------------------------------------------------------------------ */

static void close_image(void)
{
    if (mounted) { f_mount(0, L"", 0); mounted = 0; }
    if (img != INVALID_HANDLE_VALUE) { FlushFileBuffers(img); CloseHandle(img); img = INVALID_HANDLE_VALUE; }
    img_path[0] = 0;
    wcscpy(cwd, L"/");
    refresh();
}

static int open_file(const WCHAR *path, int ro, int creating)
{
    LARGE_INTEGER sz;
    img = CreateFileW(path, ro ? GENERIC_READ : GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_EXISTING,
                      FILE_ATTRIBUTE_NORMAL, 0);
    if (img == INVALID_HANDLE_VALUE) {
        msg(MB_ICONERROR, L"Cannot open\n%s\n\n%s", path,
            GetLastError() == ERROR_SHARING_VIOLATION ? L"Another program (an emulator?) is using it." : L"Check the file exists and is not read-only.");
        return 0;
    }
    GetFileSizeEx(img, &sz);
    if (!creating && (sz.QuadPart < (LONGLONG)MIN_MB * 1048576 || sz.QuadPart > (LONGLONG)MAX_MB * 1048576)) {
        CloseHandle(img);
        img = INVALID_HANDLE_VALUE;
        msg(MB_ICONERROR, L"This image is %.1f MB.\n\nCalcIDE images must be between %d MB and %d MB (2 GB).", sz.QuadPart / 1048576.0, MIN_MB, MAX_MB);
        return 0;
    }
    img_sectors = (DWORD)(sz.QuadPart / SECTOR);
    img_ro = ro;
    wcsncpy(img_path, path, MAX_PATH - 1);
    return 1;
}

static void open_image(const WCHAR *path, int ro)
{
    FRESULT r;
    close_image();
    if (!open_file(path, ro, 0)) { refresh(); return; }
    r = f_mount(&fs, L"", 1);
    if (r != FR_OK) {
        CloseHandle(img);
        img = INVALID_HANDLE_VALUE;
        img_path[0] = 0;
        msg(MB_ICONERROR, L"Cannot read the image:\n%s", fr_text(r));
        refresh();
        return;
    }
    mounted = 1;
    wcscpy(cwd, L"/");
    refresh();
}

static void cmd_open(int ro)
{
    WCHAR path[MAX_PATH] = L"";
    OPENFILENAMEW of;
    memset(&of, 0, sizeof of);
    of.lStructSize = sizeof of;
    of.hwndOwner = hwnd;
    of.lpstrFilter = L"Disk images (*.img;*.bin;*.ima)\0*.img;*.bin;*.ima\0All files\0*.*\0";
    of.lpstrFile = path;
    of.nMaxFile = MAX_PATH;
    of.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&of)) open_image(path, ro);
}

/* the New Image form */
static struct { HWND w, size, label, fmt, part; int done, ok; int mb; WCHAR lab[12]; int fsel; int mbr; } nf;

static LRESULT CALLBACK new_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_COMMAND) {
        int id = LOWORD(wp);
        if (id == IDOK) {
            WCHAR b[32];
            GetWindowTextW(nf.size, b, 32);
            nf.mb = _wtoi(b);
            if (nf.mb < MIN_MB || nf.mb > MAX_MB) {
                MessageBoxW(w, L"The size must be from 32 MB to 2048 MB (2 GB).", APP_NAME, MB_ICONWARNING);
                return 0;
            }
            GetWindowTextW(nf.label, nf.lab, 12);
            nf.fsel = (int)SendMessageW(nf.fmt, CB_GETCURSEL, 0, 0);
            nf.mbr = SendMessageW(nf.part, BM_GETCHECK, 0, 0) == BST_CHECKED;
            nf.ok = 1;
            nf.done = 1;
        } else if (id == IDCANCEL) nf.done = 1;
        else if (id >= 300 && id < 306 && HIWORD(wp) == BN_CLICKED) {
            static const WCHAR *sz[] = {L"32", L"64", L"128", L"256", L"512", L"2048"};
            SetWindowTextW(nf.size, sz[id - 300]);
        }
        return 0;
    }
    if (m == WM_CLOSE) { nf.done = 1; return 0; }
    return DefWindowProcW(w, m, wp, lp);
}

static HWND mk(const WCHAR *cls, const WCHAR *text, DWORD style, int x, int y, int cw, int ch, HWND parent, int id)
{
    HWND c = CreateWindowExW(!wcscmp(cls, L"EDIT") ? WS_EX_CLIENTEDGE : 0, cls, text, WS_CHILD | WS_VISIBLE | style,
                             x, y, cw, ch, parent, (HMENU)(INT_PTR)id, hinst, 0);
    SendMessageW(c, WM_SETFONT, (WPARAM)ui_font, TRUE);
    return c;
}

static int new_form(void)
{
    MSG mg;
    RECT r;
    int i;
    static const WCHAR *quick[] = {L"32 MB", L"64 MB", L"128 MB", L"256 MB", L"512 MB", L"2 GB"};
    memset(&nf, 0, sizeof nf);
    GetWindowRect(hwnd, &r);
    nf.w = CreateWindowExW(WS_EX_DLGMODALFRAME, L"CalcImgNew", L"New disk image", WS_POPUP | WS_CAPTION | WS_SYSMENU,
                           r.left + 80, r.top + 80, 420, 300, hwnd, 0, hinst, 0);
    mk(L"STATIC", L"Size in MB (32 to 2048):", 0, 16, 18, 170, 20, nf.w, -1);
    nf.size = mk(L"EDIT", L"256", ES_NUMBER | WS_TABSTOP, 190, 15, 80, 22, nf.w, 310);
    for (i = 0; i < 6; i++) mk(L"BUTTON", quick[i], BS_PUSHBUTTON, 16 + i * 64, 46, 60, 24, nf.w, 300 + i);
    mk(L"STATIC", L"Volume label (up to 11):", 0, 16, 88, 170, 20, nf.w, -1);
    nf.label = mk(L"EDIT", L"CALCIDE", WS_TABSTOP, 190, 85, 160, 22, nf.w, 311);
    SendMessageW(nf.label, EM_LIMITTEXT, 11, 0);
    mk(L"STATIC", L"File system:", 0, 16, 122, 170, 20, nf.w, -1);
    nf.fmt = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, 190, 119, 200, 200, nf.w, 312);
    SendMessageW(nf.fmt, CB_ADDSTRING, 0, (LPARAM)L"Automatic (recommended)");
    SendMessageW(nf.fmt, CB_ADDSTRING, 0, (LPARAM)L"FAT16");
    SendMessageW(nf.fmt, CB_ADDSTRING, 0, (LPARAM)L"FAT32");
    SendMessageW(nf.fmt, CB_SETCURSEL, 0, 0);
    nf.part = mk(L"BUTTON", L"Partition table, like a real SD card", BS_AUTOCHECKBOX | WS_TABSTOP, 16, 156, 330, 22, nf.w, 313);
    SendMessageW(nf.part, BM_SETCHECK, BST_CHECKED, 0);
    mk(L"BUTTON", L"Create...", BS_DEFPUSHBUTTON | WS_TABSTOP, 200, 210, 95, 30, nf.w, IDOK);
    mk(L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, 302, 210, 95, 30, nf.w, IDCANCEL);
    ShowWindow(nf.w, SW_SHOW);
    EnableWindow(hwnd, FALSE);
    SetFocus(nf.size);
    while (!nf.done && GetMessageW(&mg, 0, 0, 0)) {
        if (IsDialogMessageW(nf.w, &mg)) continue;
        TranslateMessage(&mg);
        DispatchMessageW(&mg);
    }
    EnableWindow(hwnd, TRUE);
    DestroyWindow(nf.w);
    SetForegroundWindow(hwnd);
    return nf.ok;
}

static FRESULT make_image(const WCHAR *path);

static void cmd_new(void)
{
    WCHAR path[MAX_PATH] = L"card.img";
    OPENFILENAMEW of;
    FRESULT r;
    HCURSOR old;
    if (!new_form()) return;
    memset(&of, 0, sizeof of);
    of.lStructSize = sizeof of;
    of.hwndOwner = hwnd;
    of.lpstrFilter = L"Disk images (*.img)\0*.img\0";
    of.lpstrDefExt = L"img";
    of.lpstrFile = path;
    of.nMaxFile = MAX_PATH;
    of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&of)) return;
    close_image();
    old = SetCursor(LoadCursor(0, IDC_WAIT));
    r = make_image(path);
    SetCursor(old);
    if (r == FR_OK) { mounted = 1; wcscpy(cwd, L"/"); }
    refresh();
}


/* create PATH as an nf.mb MB image, format it and mount it */
static FRESULT make_image(const WCHAR *path)
{
    HANDLE h;
    LARGE_INTEGER sz;
    MKFS_PARM opt;
    BYTE *work;
    FRESULT r;
    h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) { if (!quiet) msg(MB_ICONERROR, L"Cannot create\n%s", path); return FR_DENIED; }
    sz.QuadPart = (LONGLONG)nf.mb * 1048576;
    if (!SetFilePointerEx(h, sz, 0, FILE_BEGIN) || !SetEndOfFile(h)) {
        CloseHandle(h);
        DeleteFileW(path);
        if (!quiet) msg(MB_ICONERROR, L"Not enough disk space for a %d MB image.", nf.mb);
        return FR_DENIED;
    }
    CloseHandle(h);
    if (!open_file(path, 0, 1)) return FR_DISK_ERR;
    memset(&opt, 0, sizeof opt);
    opt.fmt = (BYTE)(nf.fsel == 1 ? FM_FAT : nf.fsel == 2 ? FM_FAT32 : (FM_FAT | FM_FAT32));
    if (!nf.mbr) opt.fmt |= FM_SFD;
    work = (BYTE *)malloc(64 * 1024);
    r = work ? f_mkfs(L"", &opt, work, 64 * 1024) : FR_NOT_ENOUGH_CORE;
    free(work);
    if (r == FR_OK) r = f_mount(&fs, L"", 1);
    if (r == FR_OK && nf.lab[0]) {
        WCHAR *p;
        for (p = nf.lab; *p; p++) *p = towupper(*p);
        f_setlabel(nf.lab);
        /* the boot sector copy of the label too, so every OS agrees */
        {
            BYTE s[SECTOR];
            LBA_t vbr = fs.volbase;
            if (disk_read(0, s, vbr, 1) == RES_OK) {
                int at = fs.fs_type == FS_FAT32 ? 71 : 43, k, n = (int)wcslen(nf.lab);
                for (k = 0; k < 11; k++) s[at + k] = (BYTE)(k < n && nf.lab[k] < 128 ? nf.lab[k] : ' ');
                disk_write(0, s, vbr, 1);
            }
        }
        f_mount(0, L"", 0);
        r = f_mount(&fs, L"", 1);
    }
    if (r != FR_OK) {
        CloseHandle(img);
        img = INVALID_HANDLE_VALUE;
        DeleteFileW(path);
        if (!quiet) msg(MB_ICONERROR, L"Formatting failed: %s", fr_text(r));
    }
    return r;
}

/* ------------------------------------------------------------------ */
/* adding files                                                        */
/* ------------------------------------------------------------------ */

static int copied, failed;
static WCHAR first_err[600];

static void note_fail(const WCHAR *what, const WCHAR *why)
{
    failed++;
    if (!first_err[0]) _snwprintf(first_err, 599, L"%s\n%s", what, why);
}

static void set_time(const WCHAR *dst, const FILETIME *ft)
{
    FILETIME lt;
    SYSTEMTIME st;
    FILINFO fi;
    if (!FileTimeToLocalFileTime(ft, &lt) || !FileTimeToSystemTime(&lt, &st) || st.wYear < 1980) return;
    fi.fdate = (WORD)(((st.wYear - 1980) << 9) | (st.wMonth << 5) | st.wDay);
    fi.ftime = (WORD)((st.wHour << 11) | (st.wMinute << 5) | (st.wSecond >> 1));
    f_utime(dst, &fi);
}

static void add_one(const WCHAR *src, const WCHAR *dstdir)
{
    WCHAR dst[1024];
    const WCHAR *base = wcsrchr(src, L'\\');
    WIN32_FILE_ATTRIBUTE_DATA a;
    base = base ? base + 1 : src;
    join(dst, 1024, dstdir, base);
    if (!GetFileAttributesExW(src, GetFileExInfoStandard, &a)) { note_fail(src, L"cannot read it"); return; }
    if (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        WCHAR pat[MAX_PATH + 4], child[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE fh;
        FRESULT r = f_mkdir(dst);
        if (r != FR_OK && r != FR_EXIST) { note_fail(dst, fr_text(r)); return; }
        _snwprintf(pat, MAX_PATH + 3, L"%s\\*", src);
        fh = FindFirstFileW(pat, &fd);
        if (fh == INVALID_HANDLE_VALUE) return;
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf(child, MAX_PATH - 1, L"%s\\%s", src, fd.cFileName);
            child[MAX_PATH - 1] = 0;
            add_one(child, dst);
        } while (FindNextFileW(fh, &fd));
        FindClose(fh);
        set_time(dst, &a.ftLastWriteTime);
        return;
    }
    {
        HANDLE in = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0);
        FIL out;
        FRESULT r;
        static BYTE buf[64 * 1024];
        DWORD got;
        UINT put;
        ULONGLONG size = ((ULONGLONG)a.nFileSizeHigh << 32) | a.nFileSizeLow;
        if (in == INVALID_HANDLE_VALUE) { note_fail(src, L"cannot open it"); return; }
        if (size > 0xFFFFFFFFull) { CloseHandle(in); note_fail(src, L"larger than 4 GB, which FAT cannot store"); return; }
        r = f_open(&out, dst, FA_CREATE_ALWAYS | FA_WRITE);
        if (r != FR_OK) { CloseHandle(in); note_fail(dst, fr_text(r)); return; }
        while (ReadFile(in, buf, sizeof buf, &got, 0) && got) {
            r = f_write(&out, buf, got, &put);
            if (r != FR_OK || put != got) { if (r == FR_OK) r = FR_DENIED; break; }
        }
        CloseHandle(in);
        f_close(&out);
        if (r != FR_OK) { f_unlink(dst); note_fail(dst, r == FR_DENIED ? L"the image is full" : fr_text(r)); return; }
        set_time(dst, &a.ftLastWriteTime);
        copied++;
    }
}

static void add_paths(WCHAR **paths, int n)
{
    HCURSOR old = SetCursor(LoadCursor(0, IDC_WAIT));
    int i;
    copied = failed = 0;
    first_err[0] = 0;
    for (i = 0; i < n; i++) add_one(paths[i], cwd);
    f_sync(0);
    FlushFileBuffers(img);
    SetCursor(old);
    refresh();
    if (failed) msg(MB_ICONWARNING, L"%d file(s) added, %d failed.\n\nFirst problem:\n%s", copied, failed, first_err);
}

static void cmd_add_files(void)
{
    static WCHAR buf[64 * 1024];
    OPENFILENAMEW of;
    WCHAR *paths[1024];
    int n = 0;
    buf[0] = 0;
    memset(&of, 0, sizeof of);
    of.lStructSize = sizeof of;
    of.hwndOwner = hwnd;
    of.lpstrFilter = L"All files\0*.*\0";
    of.lpstrFile = buf;
    of.nMaxFile = sizeof buf / sizeof buf[0];
    of.lpstrTitle = L"Add files to the image";
    of.Flags = OFN_FILEMUSTEXIST | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
    if (!GetOpenFileNameW(&of)) return;
    {
        /* "dir\0name1\0name2\0\0", or a single full path */
        WCHAR *dir = buf, *p = buf + wcslen(buf) + 1;
        static WCHAR store[1024][MAX_PATH];
        if (!*p) paths[n++] = buf;
        else for (; *p && n < 1024; p += wcslen(p) + 1) {
            _snwprintf(store[n], MAX_PATH - 1, L"%s\\%s", dir, p);
            store[n][MAX_PATH - 1] = 0;
            paths[n] = store[n];
            n++;
        }
    }
    add_paths(paths, n);
}

static int pick_folder(const WCHAR *title, WCHAR *out)
{
    BROWSEINFOW bi;
    LPITEMIDLIST id;
    memset(&bi, 0, sizeof bi);
    bi.hwndOwner = hwnd;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    id = SHBrowseForFolderW(&bi);
    if (!id) return 0;
    SHGetPathFromIDListW(id, out);
    CoTaskMemFree(id);
    return out[0] != 0;
}

static void cmd_add_folder(void)
{
    WCHAR dir[MAX_PATH], *p = dir;
    if (pick_folder(L"Add a folder (and everything in it) to the image", dir)) add_paths(&p, 1);
}

/* ------------------------------------------------------------------ */
/* extracting, deleting, renaming                                      */
/* ------------------------------------------------------------------ */

static void extract_one(const WCHAR *src, int isdir, const WCHAR *dstdir)
{
    WCHAR dst[MAX_PATH];
    const WCHAR *base = wcsrchr(src, L'/');
    base = base ? base + 1 : src;
    _snwprintf(dst, MAX_PATH - 1, L"%s\\%s", dstdir, base);
    dst[MAX_PATH - 1] = 0;
    if (isdir) {
        DIR d;
        FILINFO fi;
        WCHAR child[1024];
        CreateDirectoryW(dst, 0);
        if (f_opendir(&d, src) != FR_OK) { note_fail(src, L"cannot open the folder"); return; }
        while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
            join(child, 1024, src, fi.fname);
            extract_one(child, (fi.fattrib & AM_DIR) != 0, dst);
        }
        f_closedir(&d);
        return;
    }
    {
        FIL in;
        HANDLE out;
        static BYTE buf[64 * 1024];
        UINT got;
        DWORD put;
        FRESULT r = f_open(&in, src, FA_READ);
        if (r != FR_OK) { note_fail(src, fr_text(r)); return; }
        out = CreateFileW(dst, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (out == INVALID_HANDLE_VALUE) { f_close(&in); note_fail(dst, L"cannot create it on the PC"); return; }
        while (f_read(&in, buf, sizeof buf, &got) == FR_OK && got) WriteFile(out, buf, got, &put, 0);
        f_close(&in);
        CloseHandle(out);
        copied++;
    }
}

/* the selected rows, as full paths inside the image */
static int selection(WCHAR (*names)[1024], int *isdir, int max)
{
    int i = -1, n = 0;
    WCHAR t[512];
    while ((i = ListView_GetNextItem(hlist, i, LVNI_SELECTED)) >= 0 && n < max) {
        LVITEMW it;
        memset(&it, 0, sizeof it);
        it.mask = LVIF_PARAM | LVIF_TEXT;
        it.iItem = i;
        it.pszText = t;
        it.cchTextMax = 512;
        ListView_GetItem(hlist, &it);
        if (it.lParam == 2) continue;                   /* ".." */
        join(names[n], 1024, cwd, t);
        isdir[n] = (int)it.lParam;
        n++;
    }
    return n;
}

static WCHAR (*sel_names)[1024];
static int sel_dir[4096];

static void cmd_extract(void)
{
    WCHAR dir[MAX_PATH];
    int n, i;
    HCURSOR old;
    if (!sel_names) sel_names = malloc(sizeof(WCHAR[1024]) * 4096);
    n = selection(sel_names, sel_dir, 4096);
    if (!n) {
        /* nothing selected: everything in this folder */
        ListView_SetItemState(hlist, -1, LVIS_SELECTED, LVIS_SELECTED);
        n = selection(sel_names, sel_dir, 4096);
        if (!n) { msg(MB_ICONINFORMATION, L"This folder is empty."); return; }
    }
    if (!pick_folder(L"Extract to which folder on the PC?", dir)) return;
    old = SetCursor(LoadCursor(0, IDC_WAIT));
    copied = failed = 0;
    first_err[0] = 0;
    for (i = 0; i < n; i++) extract_one(sel_names[i], sel_dir[i], dir);
    SetCursor(old);
    if (failed) msg(MB_ICONWARNING, L"%d file(s) extracted, %d failed.\n\nFirst problem:\n%s", copied, failed, first_err);
    else msg(MB_ICONINFORMATION, L"%d file(s) extracted to\n%s", copied, dir);
}

static FRESULT remove_tree(const WCHAR *path, int isdir)
{
    if (isdir) {
        DIR d;
        FILINFO fi;
        WCHAR child[1024];
        FRESULT r = f_opendir(&d, path);
        if (r != FR_OK) return r;
        while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
            join(child, 1024, path, fi.fname);
            r = remove_tree(child, (fi.fattrib & AM_DIR) != 0);
            if (r != FR_OK) { f_closedir(&d); return r; }
            f_rewinddir(&d);                /* the folder changed under us */
        }
        f_closedir(&d);
    }
    return f_unlink(path);
}

static void cmd_delete(void)
{
    int n, i;
    FRESULT r = FR_OK;
    if (!sel_names) sel_names = malloc(sizeof(WCHAR[1024]) * 4096);
    n = selection(sel_names, sel_dir, 4096);
    if (!n) return;
    if (MessageBoxW(hwnd, n == 1 ? L"Delete the selected item from the image?\n(Folders are deleted with everything inside.)"
                                 : L"Delete the selected items from the image?\n(Folders are deleted with everything inside.)",
                    APP_NAME, MB_ICONQUESTION | MB_YESNO) != IDYES) return;
    for (i = 0; i < n && r == FR_OK; i++) r = remove_tree(sel_names[i], sel_dir[i]);
    f_sync(0);
    refresh();
    if (r != FR_OK) msg(MB_ICONERROR, L"Delete failed: %s", fr_text(r));
}

/* a one-line text prompt */
static struct { HWND w, e; int done, ok; WCHAR text[256]; } ask;

static LRESULT CALLBACK ask_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL)) {
        if (LOWORD(wp) == IDOK) { GetWindowTextW(ask.e, ask.text, 256); ask.ok = 1; }
        ask.done = 1;
        return 0;
    }
    if (m == WM_CLOSE) { ask.done = 1; return 0; }
    return DefWindowProcW(w, m, wp, lp);
}

static int prompt(const WCHAR *title, const WCHAR *label, const WCHAR *initial, int limit)
{
    MSG mg;
    RECT r;
    memset(&ask, 0, sizeof ask);
    GetWindowRect(hwnd, &r);
    ask.w = CreateWindowExW(WS_EX_DLGMODALFRAME, L"CalcImgAsk", title, WS_POPUP | WS_CAPTION | WS_SYSMENU,
                            r.left + 100, r.top + 120, 400, 160, hwnd, 0, hinst, 0);
    mk(L"STATIC", label, 0, 16, 14, 360, 20, ask.w, -1);
    ask.e = mk(L"EDIT", initial, ES_AUTOHSCROLL | WS_TABSTOP, 16, 38, 360, 24, ask.w, 320);
    if (limit) SendMessageW(ask.e, EM_LIMITTEXT, limit, 0);
    mk(L"BUTTON", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 180, 78, 95, 28, ask.w, IDOK);
    mk(L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, 282, 78, 95, 28, ask.w, IDCANCEL);
    ShowWindow(ask.w, SW_SHOW);
    EnableWindow(hwnd, FALSE);
    SetFocus(ask.e);
    SendMessageW(ask.e, EM_SETSEL, 0, -1);
    while (!ask.done && GetMessageW(&mg, 0, 0, 0)) {
        if (IsDialogMessageW(ask.w, &mg)) continue;
        TranslateMessage(&mg);
        DispatchMessageW(&mg);
    }
    EnableWindow(hwnd, TRUE);
    DestroyWindow(ask.w);
    SetForegroundWindow(hwnd);
    return ask.ok && ask.text[0];
}

static void cmd_mkdir(void)
{
    WCHAR p[1024];
    FRESULT r;
    if (!prompt(L"New folder", L"Name of the new folder:", L"New folder", 0)) return;
    join(p, 1024, cwd, ask.text);
    r = f_mkdir(p);
    refresh();
    if (r != FR_OK) msg(MB_ICONERROR, L"Cannot make the folder: %s", fr_text(r));
}

static void cmd_rename(void)
{
    WCHAR names[1][1024], to[1024];
    int isdir;
    const WCHAR *base;
    FRESULT r;
    if (selection(names, &isdir, 1) != 1) return;
    base = wcsrchr(names[0], L'/') + 1;
    if (!prompt(L"Rename", L"New name:", base, 0) || !wcscmp(ask.text, base)) return;
    join(to, 1024, cwd, ask.text);
    r = f_rename(names[0], to);
    refresh();
    if (r != FR_OK) msg(MB_ICONERROR, L"Cannot rename: %s", fr_text(r));
}

static void cmd_label(void)
{
    WCHAR lab[24] = L"", *p;
    FRESULT r;
    f_getlabel(L"", lab, 0);
    if (!prompt(L"Volume label", L"Volume label (up to 11 letters and digits; empty removes it):", lab, 11) && !ask.ok) return;
    for (p = ask.text; *p; p++) *p = towupper(*p);
    r = f_setlabel(ask.text[0] ? ask.text : L"");
    update_status();
    if (r != FR_OK) msg(MB_ICONERROR, L"Cannot set the label: %s", fr_text(r));
}

static void cmd_props(void)
{
    DWORD fre;
    FATFS *pfs;
    WCHAR t[32], f[32], u[32], lab[24] = L"";
    ULONGLONG tot, fr;
    if (f_getfree(L"", &fre, &pfs) != FR_OK) return;
    tot = (ULONGLONG)(pfs->n_fatent - 2) * pfs->csize * SECTOR;
    fr = (ULONGLONG)fre * pfs->csize * SECTOR;
    fmt_size(tot, t, 32);
    fmt_size(fr, f, 32);
    fmt_size(tot - fr, u, 32);
    f_getlabel(L"", lab, 0);
    msg(MB_ICONINFORMATION,
        L"Image file:\t%s\nImage size:\t%.1f MB\nFile system:\t%s%s\nLabel:\t\t%s\nCluster size:\t%u bytes\n\nCapacity:\t%s\nUsed:\t\t%s\nFree:\t\t%s\n\n"
        L"Use it on the PicoCalc with:\n    mount %s D:",
        img_path, img_sectors / 2048.0, fs_name(), fs.volbase ? L" (in a partition)" : L"", lab[0] ? lab : L"(none)",
        (unsigned)(pfs->csize * SECTOR), t, u, f, wcsrchr(img_path, L'\\') ? wcsrchr(img_path, L'\\') + 1 : img_path);
}

static void go_up(void)
{
    WCHAR *s;
    if (!wcscmp(cwd, L"/")) return;
    s = wcsrchr(cwd, L'/');
    if (s == cwd) cwd[1] = 0; else *s = 0;
    refresh();
}

static void activate(int row)
{
    LVITEMW it;
    WCHAR t[512], p[1024];
    memset(&it, 0, sizeof it);
    it.mask = LVIF_PARAM | LVIF_TEXT;
    it.iItem = row;
    it.pszText = t;
    it.cchTextMax = 512;
    if (!ListView_GetItem(hlist, &it)) return;
    if (it.lParam == 2) { go_up(); return; }
    if (it.lParam == 1) {
        join(p, 1024, cwd, t);
        wcsncpy(cwd, p, 1023);
        refresh();
    }
}

/* ------------------------------------------------------------------ */
/* the main window                                                     */
/* ------------------------------------------------------------------ */

static void build_menu(void)
{
    HMENU bar = CreateMenu(), f = CreatePopupMenu(), e = CreatePopupMenu(), im = CreatePopupMenu(), h = CreatePopupMenu();
    AppendMenuW(f, MF_STRING, ID_NEW, L"&New Image...\tCtrl+N");
    AppendMenuW(f, MF_STRING, ID_OPEN, L"&Open Image...\tCtrl+O");
    AppendMenuW(f, MF_STRING, ID_OPENRO, L"Open &Read-only...");
    AppendMenuW(f, MF_STRING, ID_CLOSE, L"&Close Image");
    AppendMenuW(f, MF_SEPARATOR, 0, 0);
    AppendMenuW(f, MF_STRING, ID_EXIT, L"E&xit");
    AppendMenuW(e, MF_STRING, ID_ADDFILES, L"&Add Files...\tIns");
    AppendMenuW(e, MF_STRING, ID_ADDFOLDER, L"Add &Folder...");
    AppendMenuW(e, MF_STRING, ID_EXTRACT, L"&Extract...\tCtrl+E");
    AppendMenuW(e, MF_SEPARATOR, 0, 0);
    AppendMenuW(e, MF_STRING, ID_MKDIR, L"New Fol&der...\tCtrl+Shift+N");
    AppendMenuW(e, MF_STRING, ID_RENAME, L"Re&name...\tF2");
    AppendMenuW(e, MF_STRING, ID_DELETE, L"&Delete\tDel");
    AppendMenuW(e, MF_SEPARATOR, 0, 0);
    AppendMenuW(e, MF_STRING, ID_SELALL, L"Select &All\tCtrl+A");
    AppendMenuW(e, MF_STRING, ID_UP, L"&Up One Folder\tBackspace");
    AppendMenuW(e, MF_STRING, ID_REFRESH, L"Re&fresh\tF5");
    AppendMenuW(im, MF_STRING, ID_LABEL, L"Set &Label...");
    AppendMenuW(im, MF_STRING, ID_PROPS, L"&Properties...");
    AppendMenuW(h, MF_STRING, ID_ABOUT, L"&About");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)f, L"&File");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)e, L"&Edit");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)im, L"&Image");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)h, L"&Help");
    SetMenu(hwnd, bar);
}

static void layout(void)
{
    RECT r;
    int i, sh = 22;
    GetClientRect(hwnd, &r);
    for (i = 0; i < 9; i++) MoveWindow(hbtn[i], 6 + i * 92, 6, 88, 28, TRUE);
    MoveWindow(hpath, 6, 40, r.right - 12, 22, TRUE);
    MoveWindow(hlist, 6, 66, r.right - 12, r.bottom - 66 - sh - 4, TRUE);
    MoveWindow(hstatus, 0, r.bottom - sh, r.right, sh, TRUE);
}

static void create_children(void)
{
    static const struct { const WCHAR *t; int id; } b[9] = {
        {L"New...", ID_NEW}, {L"Open...", ID_OPEN}, {L"Up", ID_UP}, {L"Add Files", ID_ADDFILES}, {L"Add Folder", ID_ADDFOLDER},
        {L"Extract", ID_EXTRACT}, {L"New Folder", ID_MKDIR}, {L"Delete", ID_DELETE}, {L"Properties", ID_PROPS}};
    LVCOLUMNW c;
    int i;
    static const WCHAR *cols[4] = {L"Name", L"Size", L"Type", L"Modified"};
    static const int w[4] = {300, 100, 80, 140};
    for (i = 0; i < 9; i++) hbtn[i] = mk(L"BUTTON", b[i].t, BS_PUSHBUTTON, 0, 0, 10, 10, hwnd, b[i].id);
    hpath = mk(L"EDIT", L"", ES_READONLY | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, ID_PATH);
    hlist = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | WS_TABSTOP,
                            0, 0, 10, 10, hwnd, (HMENU)ID_LIST, hinst, 0);
    SendMessageW(hlist, WM_SETFONT, (WPARAM)ui_font, TRUE);
    ListView_SetExtendedListViewStyle(hlist, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    for (i = 0; i < 4; i++) {
        memset(&c, 0, sizeof c);
        c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM | LVCF_FMT;
        c.fmt = i == 1 ? LVCFMT_RIGHT : LVCFMT_LEFT;
        c.pszText = (WCHAR *)cols[i];
        c.cx = w[i];
        c.iSubItem = i;
        ListView_InsertColumn(hlist, i, &c);
    }
    hstatus = mk(L"STATIC", L"", SS_LEFTNOWORDWRAP | SS_SUNKEN | SS_CENTERIMAGE, 0, 0, 10, 10, hwnd, ID_STATUS);
}

static void on_command(int id)
{
    switch (id) {
    case ID_NEW: cmd_new(); break;
    case ID_OPEN: cmd_open(0); break;
    case ID_OPENRO: cmd_open(1); break;
    case ID_CLOSE: close_image(); break;
    case ID_EXIT: PostMessageW(hwnd, WM_CLOSE, 0, 0); break;
    case ID_ADDFILES: if (mounted && !img_ro) cmd_add_files(); break;
    case ID_ADDFOLDER: if (mounted && !img_ro) cmd_add_folder(); break;
    case ID_EXTRACT: if (mounted) cmd_extract(); break;
    case ID_MKDIR: if (mounted && !img_ro) cmd_mkdir(); break;
    case ID_RENAME: if (mounted && !img_ro) cmd_rename(); break;
    case ID_DELETE: if (mounted && !img_ro) cmd_delete(); break;
    case ID_UP: if (mounted) go_up(); break;
    case ID_REFRESH: if (mounted) refresh(); break;
    case ID_SELALL: ListView_SetItemState(hlist, -1, LVIS_SELECTED, LVIS_SELECTED); break;
    case ID_LABEL: if (mounted && !img_ro) cmd_label(); break;
    case ID_PROPS: if (mounted) cmd_props(); break;
    case ID_ABOUT:
        msg(MB_ICONINFORMATION, APP_NAME L" " APP_VER L"\n\nCreate FAT disk images (32 MB to 2 GB) and edit what is in them, "
            L"for CalcIDE on the ClockworkPi PicoCalc (mount IMAGE.img D:), PicoCalcEmu, or a real SD card.\n\n"
            L"Drag files or folders onto the window to add them; drag a .img file onto it to open it.\n\n"
            L"File system: FatFs by ChaN. MIT licence, part of CalcIDE.");
        break;
    }
}

static LRESULT CALLBACK main_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_CREATE:
        hwnd = w;
        create_children();
        build_menu();
        DragAcceptFiles(w, TRUE);
        return 0;
    case WM_SIZE: layout(); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO *)lp)->ptMinTrackSize.x = 860; ((MINMAXINFO *)lp)->ptMinTrackSize.y = 360; return 0;
    case WM_COMMAND: on_command(LOWORD(wp)); return 0;
    case WM_NOTIFY: {
        NMHDR *h = (NMHDR *)lp;
        if (h->idFrom == ID_LIST && h->code == NM_DBLCLK) { activate(((NMITEMACTIVATE *)lp)->iItem); return 0; }
        if (h->idFrom == ID_LIST && h->code == LVN_KEYDOWN) {
            WORD k = ((NMLVKEYDOWN *)lp)->wVKey;
            int ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
            if (k == VK_RETURN) activate(ListView_GetNextItem(hlist, -1, LVNI_FOCUSED));
            else if (k == VK_BACK) on_command(ID_UP);
            else if (k == VK_DELETE) on_command(ID_DELETE);
            else if (k == VK_INSERT) on_command(ID_ADDFILES);
            else if (k == VK_F2) on_command(ID_RENAME);
            else if (k == VK_F5) on_command(ID_REFRESH);
            else if (ctrl && k == 'A') on_command(ID_SELALL);
            else if (ctrl && k == 'E') on_command(ID_EXTRACT);
            else if (ctrl && shift && k == 'N') on_command(ID_MKDIR);
            else if (ctrl && k == 'N') on_command(ID_NEW);
            else if (ctrl && k == 'O') on_command(ID_OPEN);
            return 0;
        }
        break;
    }
    case WM_DROPFILES: {
        HDROP d = (HDROP)wp;
        UINT n = DragQueryFileW(d, 0xFFFFFFFF, 0, 0), i;
        static WCHAR store[256][MAX_PATH];
        WCHAR *paths[256];
        int k = 0;
        for (i = 0; i < n && i < 256; i++) { DragQueryFileW(d, i, store[i], MAX_PATH); paths[k++] = store[i]; }
        DragFinish(d);
        /* a single .img onto the window opens it; anything else is added */
        if (k == 1) {
            const WCHAR *ext = wcsrchr(paths[0], L'.');
            DWORD at = GetFileAttributesW(paths[0]);
            if (ext && !_wcsicmp(ext, L".img") && !(at & FILE_ATTRIBUTE_DIRECTORY) &&
                (!mounted || MessageBoxW(w, L"Open this image?\n\n(No = add the .img file into the current image.)", APP_NAME, MB_YESNO | MB_ICONQUESTION) == IDYES)) {
                open_image(paths[0], 0);
                return 0;
            }
        }
        if (!mounted) { msg(MB_ICONINFORMATION, L"Open or create an image first, then drop files onto it."); return 0; }
        if (img_ro) { msg(MB_ICONWARNING, L"The image is open read-only."); return 0; }
        add_paths(paths, k);
        return 0;
    }
    case WM_CLOSE: close_image(); DestroyWindow(w); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

/* command-line use, for scripts:
 *   calcimg --new IMG MB [LABEL]       create and format an image
 *   calcimg --add IMG FILE... [--to DIR]   copy files/folders in
 *   calcimg --ls IMG [DIR]             list a folder
 *   calcimg --get IMG PATH OUTDIR      extract a file or folder
 * Output goes to the console it was started from; exit code 0 = success. */
static void cli_list(const WCHAR *dir)
{
    DIR d;
    FILINFO fi;
    if (f_opendir(&d, dir) != FR_OK) { fwprintf(stderr, L"cannot open %ls\n", dir); failed++; return; }
    while (f_readdir(&d, &fi) == FR_OK && fi.fname[0])
        wprintf(L"%ls %10lu %ls\n", (fi.fattrib & AM_DIR) ? L"D" : L"F", (unsigned long)fi.fsize, fi.fname);
    f_closedir(&d);
}

static int cli(int argc, WCHAR **argv)
{
    FRESULT r;
    int i;
    quiet = 1;
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }
    copied = failed = 0;
    if (!wcscmp(argv[1], L"--new") && argc >= 4) {
        memset(&nf, 0, sizeof nf);
        nf.mb = _wtoi(argv[3]);
        nf.mbr = 1;
        if (nf.mb < MIN_MB || nf.mb > MAX_MB) { fwprintf(stderr, L"size must be %d to %d MB\n", MIN_MB, MAX_MB); return 2; }
        wcsncpy(nf.lab, argc > 4 ? argv[4] : L"CALCIDE", 11);
        r = make_image(argv[2]);
        if (r != FR_OK) { fwprintf(stderr, L"%ls\n", fr_text(r)); return 1; }
        wprintf(L"created %ls (%d MB, %ls)\n", argv[2], nf.mb, fs_name());
        close_image();
        return 0;
    }
    if (argc < 3) return 2;
    open_image(argv[2], wcscmp(argv[1], L"--add") != 0);
    if (!mounted) return 1;
    if (!wcscmp(argv[1], L"--ls")) cli_list(argc > 3 ? argv[3] : L"/");
    else if (!wcscmp(argv[1], L"--add")) {
        WCHAR *paths[256];
        int n = 0;
        for (i = 3; i < argc && n < 256; i++) {
            if (!wcscmp(argv[i], L"--to") && i + 1 < argc) { wcsncpy(cwd, argv[++i], 1023); continue; }
            paths[n++] = argv[i];
        }
        add_paths(paths, n);
        wprintf(L"%d file(s) added\n", copied);
    } else if (!wcscmp(argv[1], L"--get") && argc >= 5) {
        FILINFO fi;
        if (f_stat(argv[3], &fi) != FR_OK) { fwprintf(stderr, L"not found: %ls\n", argv[3]); failed++; }
        else extract_one(argv[3], (fi.fattrib & AM_DIR) != 0, argv[4]);
        wprintf(L"%d file(s) extracted\n", copied);
    } else { close_image(); return 2; }
    close_image();
    return failed ? 1 : 0;
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE prev, PWSTR cmdline, int show)
{
    WNDCLASSW wc;
    MSG mg;
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_LISTVIEW_CLASSES};
    NONCLIENTMETRICSW ncm;
    int argc;
    WCHAR **argv;
    (void)prev; (void)cmdline;
    hinst = hi;
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc > 1 && argv[1][0] == L'-' && argv[1][1] == L'-') return cli(argc, argv);
    InitCommonControlsEx(&icc);
    CoInitialize(0);
    ncm.cbSize = sizeof ncm;
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0)) ui_font = CreateFontIndirectW(&ncm.lfMessageFont);
    else ui_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    memset(&wc, 0, sizeof wc);
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hIcon = LoadIcon(hi, MAKEINTRESOURCE(1));
    if (!wc.hIcon) wc.hIcon = LoadIcon(0, IDI_APPLICATION);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpfnWndProc = main_proc;
    wc.lpszClassName = L"CalcImgMain";
    RegisterClassW(&wc);
    wc.lpfnWndProc = new_proc;
    wc.lpszClassName = L"CalcImgNew";
    RegisterClassW(&wc);
    wc.lpfnWndProc = ask_proc;
    wc.lpszClassName = L"CalcImgAsk";
    RegisterClassW(&wc);
    CreateWindowExW(0, L"CalcImgMain", APP_NAME, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 900, 600, 0, 0, hi, 0);
    {
        ACCEL acc[] = {{FCONTROL | FVIRTKEY, 'N', ID_NEW}, {FCONTROL | FVIRTKEY, 'O', ID_OPEN}};
        HACCEL ha = CreateAcceleratorTableW(acc, 2);
        if (argv && argc > 1) open_image(argv[1], 0);   /* "Open with" / drag onto the .exe */
        else refresh();
        while (GetMessageW(&mg, 0, 0, 0)) {
            if (TranslateAcceleratorW(hwnd, ha, &mg)) continue;
            TranslateMessage(&mg);
            DispatchMessageW(&mg);
        }
    }
    CoUninitialize();
    return 0;
}
