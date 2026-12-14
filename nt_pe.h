#ifndef NT_PE_H
#define NT_PE_H

#include <windows.h>
#include <stdint.h>
#include <string.h>

typedef struct PEImage {
    uintptr_t base;
    uintptr_t image_end;
    uintptr_t text_start, text_end;
    uintptr_t rdata_start, rdata_end;
    uintptr_t data_start, data_end;
} PEImage;

static int pe_parse_main_module(PEImage *img) {
    memset(img, 0, sizeof(*img));
    HMODULE mod = GetModuleHandleA(NULL);
    if (!mod) return 0;
    uintptr_t base = (uintptr_t)mod;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const IMAGE_NT_HEADERS64 *nt = (const IMAGE_NT_HEADERS64 *)(base + (uintptr_t)dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return 0;

    img->base = base;
    img->image_end = base + (uintptr_t)nt->OptionalHeader.SizeOfImage;

    const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        uintptr_t s = base + (uintptr_t)sec[i].VirtualAddress;
        uintptr_t vsz = sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
        uintptr_t rsz = sec[i].SizeOfRawData;
        uintptr_t e_virt = s + vsz;
        uintptr_t e_raw = s + (rsz < vsz ? rsz : vsz);
        DWORD ch = sec[i].Characteristics;

        if ((ch & IMAGE_SCN_MEM_EXECUTE) && (ch & IMAGE_SCN_MEM_READ)) {
            if (!img->text_start || (e_raw - s) > (img->text_end - img->text_start)) {
                img->text_start = s;
                img->text_end   = e_raw;
            }
        } else if ((ch & IMAGE_SCN_MEM_READ) && !(ch & IMAGE_SCN_MEM_WRITE)) {
            if (!img->rdata_start || (e_raw - s) > (img->rdata_end - img->rdata_start)) {
                img->rdata_start = s;
                img->rdata_end   = e_raw;
            }
        } else if ((ch & IMAGE_SCN_MEM_READ) && (ch & IMAGE_SCN_MEM_WRITE)) {
            if (!img->data_start || (e_virt - s) > (img->data_end - img->data_start)) {
                img->data_start = s;
                img->data_end   = e_virt;
            }
        }
    }
    return img->text_start && img->rdata_start && img->data_start;
}

#endif
