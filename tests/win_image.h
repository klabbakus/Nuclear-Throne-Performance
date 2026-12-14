/* Map sections of a private, hash-checked runner copy for offline tests. */
static void read_image(const char *file, PEImage *img, int preferred) {
    FILE *f = fopen(file, "rb");
    assert(f);
    unsigned char head[4096];
    assert(fread(head, 1, sizeof head, f) == sizeof head);
    const IMAGE_DOS_HEADER *dos = (const void *)head;
    const IMAGE_NT_HEADERS64 *nt = (const void *)(head + dos->e_lfanew);
    size_t size = nt->OptionalHeader.SizeOfImage;
    image = mmap(preferred ? (void *)(uintptr_t)nt->OptionalHeader.ImageBase : NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(image != MAP_FAILED);
    if (preferred) assert((uintptr_t)image == nt->OptionalHeader.ImageBase);
    memcpy(image, head, sizeof head);
    const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        assert((size_t)sec[i].VirtualAddress + sec[i].SizeOfRawData <= size);
        assert(!fseek(f, sec[i].PointerToRawData, SEEK_SET));
        assert(fread(image + sec[i].VirtualAddress, 1, sec[i].SizeOfRawData, f) == sec[i].SizeOfRawData);
    }
    fclose(f);
    assert(pe_parse_main_module(img));
}
