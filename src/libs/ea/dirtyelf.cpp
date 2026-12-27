// EA DirtySock's DirtyElf and DirtyDnas (retail 0x41BE58-0x41C900): the loader of the DNAS module, an ELF relocatable
// object the library patches into the EE's memory: its sections found by name, its REL relocations (R_MIPS_32, 26, HI16
// and LO16) applied against the symbol table, addresses inside the "patch table" (the program's own functions the module
// imports) replaced by the table's entries, and its exports copied over the program's stub table at 0x41BE28. Written
// from the retail asm (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the
// asm, [L], [G]. Checked against retail in tests/test_ea.cpp.
//
// Not ported: DirtyElfDefault (0x41C718: scePrintf and a `break`, what an export that was never patched does), the five
// 8-byte stubs that jump to it (0x41BE28-0x41BE48) and DirtyDnasExecute (0x41BF18, which calls them).
// [C] A context (0x2C bytes): +0 the image, +4 its size (DirtyElfShrink: the end of the last PROGBITS section), +8 / +0xC the
// first named section's address and size, +0x10 / +0x14 the second's (the symbols) address and count, +0x18 the third's
// (the names) address, +0x1C and +0x24 the two patch table descriptors {the table, the symbol's name} (+0x1C / +0x20,
// +0x24 / +0x28).
#include "ea/dirtysock.h"

extern char D_004D1030[];   // the first section's name (relocated)
extern char D_004D1038[];   // the symbols'
extern char D_004D1040[];   // the names'
extern char D_004D1048[];   // the first section's REL section
extern char D_004D1058[];   // the second relocated section
extern char D_004D1060[];   // its REL section
extern char D_004D1070[];   // the third
extern char D_004D1078[];   // its REL section
extern DirtyElf D_01EBE328;         // DirtyDnas's context
extern unsigned int D_0041BCF0[];   // the patch table of imports (the program's functions the module may call), -1 at its end
extern char D_004D1010[];           // the module's symbol of that table
extern char D_004D1020[];           // the module's symbol of the exports

// 0x0041BFB0
extern "C" int _DirtyElfValidateHeader(unsigned char *image)
{
    return *(unsigned int *)image == 0x464C457Fu;
}

// Section header n (0x28 bytes each at e_shoff).
// 0x0041BFC8
extern "C" unsigned char *_DirtyElfGetSectionByNum(DirtyElf *ctx, int n)
{
    return ctx->image + *(unsigned int *)(ctx->image + 0x20) + n * 0x28;
}

// The section called name, 0 when there is none.
// 0x0041BFE8
extern "C" unsigned char *_DirtyElfGetSectionByName(DirtyElf *ctx, char *name)
{
    B3_RETAIL_FRAME(0x60);
    unsigned char *image = ctx->image;
    unsigned char *sec = image + *(unsigned int *)(image + 0x20);
    unsigned int names = *(unsigned int *)(sec + (unsigned int)*(unsigned short *)(image + 0x32) * 0x28 + 0x10);
    unsigned int i;
    for (i = 0; i < (unsigned int)*(unsigned short *)(image + 0x30); i++) {
        if (strcmp((char *)(image + names + *(unsigned int *)sec), name) == 0)
            return sec;
        sec += 0x28;
    }
    return 0;
}

// A symbol's section's file offset (0xFFF1, absolute: 0xFFF00000).
// 0x0041C090
extern "C" unsigned int _DirtyElfGetSectionOffset(DirtyElf *ctx, unsigned int shndx)
{
    B3_RETAIL_FRAME(0x10);
    if (!(0xFEFF < shndx))
        return *(unsigned int *)(_DirtyElfGetSectionByNum(ctx, (int)shndx) + 0x10);
    if ((shndx ^ 0xFFF1) == 0)
        return 0xFFF00000u;
    return 0;
}

// The patch table's size: the bytes of words up to -1.
// 0x0041C0D0
extern "C" void _DirtyElfCalcPatchTableSize(DirtyElfPatch *p)
{
    unsigned int *w = p->src;
    unsigned int n = 0;
    if (w[0] == 0xFFFFFFFFu) {
        p->size = 0;
        return;
    }
    do {
        w++;
        n += 4;
    } while (w[0] != 0xFFFFFFFFu);
    p->size = n;
}

// A patch table made for descriptor desc (its table, then the symbol's name): 0 when the module has no such symbol.
// 0x0041C130
extern "C" int _DirtyElfSetPatchTable(DirtyElf *ctx, DirtyElfPatch *p, DirtyElfDesc *desc)
{
    B3_RETAIL_FRAME(0x30);
    p->base = DirtyElfGetSymbolAddrByName(ctx, desc->name);
    if (!p->base)
        return 0;
    p->src = desc->table;
    _DirtyElfCalcPatchTableSize(p);
    return 1;
}

// addr inside the patch table's range: the table's entry for it.
// 0x0041C188
extern "C" unsigned int _DirtyElfPatchAddr(DirtyElfPatch *p, unsigned int addr)
{
    if (addr < p->base)
        return addr;
    if (!(addr < p->base + p->size))
        return addr;
    return *(unsigned int *)((unsigned char *)p->src + (addr - p->base));
}

// The REL section relname of section name applied: R_MIPS_32 (2) and R_MIPS_26 (4) at once, R_MIPS_HI16 (5) kept (30
// at most) until a R_MIPS_LO16 (6) gives the full address, which goes into the LO16 and, with its carry, into every
// HI16 kept.
// 0x0041C1C0
extern "C" void _DirtyElfRelocateSection(DirtyElf *ctx, char *name, char *relname, DirtyElfPatch *p)
{
    B3_RETAIL_FRAME(0x2B0);
    char *symname = B3_FRAME_LOCAL(char, 0);                // [C sp+0x00]
    unsigned int *hi = B3_FRAME_LOCAL(unsigned int, 0x100);   // [C sp+0x100] 30 pairs of {word index, instruction}
    unsigned char *sec = _DirtyElfGetSectionByName(ctx, name);
    unsigned char *rel = _DirtyElfGetSectionByName(ctx, relname);
    unsigned int *entry, *data, *word;
    unsigned int count, i, nhi = 0, idx, info, type, instr, sym, full, carry, k;
    if (!sec || !rel)
        return;
    entry = (unsigned int *)(ctx->image + *(unsigned int *)(rel + 0x10));
    data = (unsigned int *)(ctx->image + *(unsigned int *)(sec + 0x10));
    count = *(unsigned int *)(rel + 0x14) >> 3;
    for (i = 0; i < count; i++, entry += 2) {
        idx = entry[0] >> 2;
        info = entry[1];
        type = info & 0xFF;
        word = data + idx;
        instr = *word;
        sym = DirtyElfGetSymbolAddrByIndex(ctx, (int)(info >> 8), symname);
        if (type == 2) {
            *word = _DirtyElfPatchAddr(p, sym + instr);
        } else if (type == 4) {
            full = _DirtyElfPatchAddr(p, sym + ((instr & 0x3FFFFFFu) << 2));
            *word = (instr & 0xFC000000u) | (full >> 2);
        } else if (type == 5) {
            if (nhi < 0x1F) {
                hi[nhi * 2] = idx;
                hi[nhi * 2 + 1] = instr;
                nhi++;
            }
        } else if (type == 6) {
            full = _DirtyElfPatchAddr(p, sym + ((hi[1] & 0xFFFF) << 16) + (unsigned int)(int)(short)instr);
            *word = (instr & 0xFFFF0000u) | (full & 0xFFFF);
            carry = (full >> 15) & 1;
            for (k = 0; k < nhi; k++)
                data[hi[k * 2]] = (hi[k * 2 + 1] & 0xFFFF0000u) | ((full >> 16) + carry);
            nhi = 0;
        }
    }
}

// The context cleared and given the two descriptors' tables and names.
// 0x0041C448
extern "C" void DirtyElfInit(DirtyElf *ctx, unsigned int *imports, char *imports_name, unsigned int *exports, char *exports_name)
{
    B3_RETAIL_FRAME(0x60);
    memset(ctx, 0, 0x2C);
    ctx->desc2.name = exports_name;
    ctx->desc1.table = imports;
    ctx->desc1.name = imports_name;
    ctx->desc2.table = exports;
}

// The image taken in if it is an ELF relocatable object for MIPS (else 0); its first section (relocated), symbols and
// names found: 1 when the first was.
// 0x0041C4B8
extern "C" int DirtyElfParse(DirtyElf *ctx, unsigned char *image, unsigned int size)
{
    B3_RETAIL_FRAME(0x50);
    int ok = 0;
    unsigned char *sec;
    if (!_DirtyElfValidateHeader(image))
        return ok;
    if (*(unsigned int *)(image + 0x10) != 0x80001u)
        return ok;
    ctx->size = size;
    ctx->image = image;
    sec = _DirtyElfGetSectionByName(ctx, D_004D1030);
    if (sec) {
        ok = 1;
        ctx->text = image + *(unsigned int *)(sec + 0x10);
        ctx->text_size = *(unsigned int *)(sec + 0x14);
    }
    sec = _DirtyElfGetSectionByName(ctx, D_004D1038);
    if (sec) {
        ctx->nsyms = *(unsigned int *)(sec + 0x14) >> 4;
        ctx->syms = image + *(unsigned int *)(sec + 0x10);
    }
    sec = _DirtyElfGetSectionByName(ctx, D_004D1040);
    if (sec)
        ctx->names = image + *(unsigned int *)(sec + 0x10);
    return ok;
}

// The module relocated into the program: the imports' addresses replaced, three sections relocated, the exports copied
// over the stub table; 0 when the module lacks the patch tables' symbols.
// 0x0041C5B0
extern "C" int DirtyElfRelocate(DirtyElf *ctx)
{
    B3_RETAIL_FRAME(0x30);
    DirtyElfPatch *p = B3_FRAME_LOCAL(DirtyElfPatch, 0);   // [C sp+0x00]
    if (!_DirtyElfSetPatchTable(ctx, p, &ctx->desc1))
        return 0;
    _DirtyElfRelocateSection(ctx, D_004D1030, D_004D1048, p);
    _DirtyElfRelocateSection(ctx, D_004D1058, D_004D1060, p);
    _DirtyElfRelocateSection(ctx, D_004D1070, D_004D1078, p);
    if (!_DirtyElfSetPatchTable(ctx, p, &ctx->desc2))
        return 0;
    memcpy(ctx->desc2.table, (void *)p->base, p->size);
    FlushCache(0);
    FlushCache(2);
    return 1;
}

// The image's size cut to the end of its last PROGBITS section.
// 0x0041C678
extern "C" void DirtyElfShrink(DirtyElf *ctx)
{
    B3_RETAIL_FRAME(0x50);
    unsigned int end = 0, v;
    int i;
    for (i = 0; i < (int)*(unsigned short *)(ctx->image + 0x30); i++) {
        unsigned char *sec = _DirtyElfGetSectionByNum(ctx, i);
        if (*(unsigned int *)(sec + 4) == 1) {
            v = *(unsigned int *)(sec + 0x10) + *(unsigned int *)(sec + 0x14);
            if (end < v)
                end = v;
        }
    }
    ctx->size = end;
}

// The exports' stubs made jumps to DirtyElfDefault again (every second word of the table).
// 0x0041C740
extern "C" void DirtyElfUnload(DirtyElf *ctx)
{
    B3_RETAIL_FRAME(0x20);
    DirtyElfPatch *p = B3_FRAME_LOCAL(DirtyElfPatch, 0);   // [C sp+0x00]
    unsigned int n, i;
    if (!_DirtyElfSetPatchTable(ctx, p, &ctx->desc2))
        return;
    n = p->size >> 2;
    for (i = 0; i < n; i += 2)
        p->src[i] = (p->src[i] & 0xFC000000u) | (0x0041C718u >> 2);   // DirtyElfDefault
    FlushCache(0);
    FlushCache(2);
}

// Symbol index's address (the module's section offset plus its value), its name copied to name; 0 without symbols.
// 0x0041C7C0
extern "C" unsigned int DirtyElfGetSymbolAddrByIndex(DirtyElf *ctx, int index, char *name)
{
    B3_RETAIL_FRAME(0x40);
    unsigned char *sym;
    name[0] = 0;
    if (!ctx->syms)
        return 0;
    sym = ctx->syms + (unsigned int)index * 0x10;
    if (ctx->names)
        strcpy(name, (char *)(ctx->names + *(unsigned int *)sym));
    return (unsigned int)(ctx->image + _DirtyElfGetSectionOffset(ctx, *(unsigned short *)(sym + 0xE))) + *(unsigned int *)(sym + 4);
}

// The address of the symbol called name; 0 when there is none.
// 0x0041C848
extern "C" unsigned int DirtyElfGetSymbolAddrByName(DirtyElf *ctx, char *name)
{
    B3_RETAIL_FRAME(0x60);
    unsigned char *sym;
    unsigned int i;
    if (!ctx->syms || !ctx->names)
        return 0;
    sym = ctx->syms;
    for (i = 0; i < ctx->nsyms; i++, sym += 0x10) {
        if (strcmp((char *)(ctx->names + *(unsigned int *)sym), name) == 0)
            return (unsigned int)(ctx->image + _DirtyElfGetSectionOffset(ctx, *(unsigned short *)(sym + 0xE))) + *(unsigned int *)(sym + 4);
    }
    return 0;
}

// The DNAS module at image (size bytes) loaded: -1 when it is no ELF object or has no .text, -2 when relocating fails, else 0.
// 0x0041BE58
extern "C" int DirtyDnasInit(unsigned char *image, unsigned int size)
{
    B3_RETAIL_FRAME(0x40);
    int r;
    DirtyElfInit(&D_01EBE328, D_0041BCF0, D_004D1010, (unsigned int *)0x0041BE28u, D_004D1020);   // (0x41BE28: _dnasexports)
    if (!DirtyElfParse(&D_01EBE328, image, size))
        return -1;
    r = DirtyElfRelocate(&D_01EBE328);
    return r ? 0 : -2;
}

// The loaded image's size cut to its last PROGBITS section's end (and returned).
// 0x0041BEE8
extern "C" unsigned int DirtyDnasShrink(void)
{
    B3_RETAIL_FRAME(0x20);
    DirtyElfShrink(&D_01EBE328);
    return D_01EBE328.size;
}

// 0x0041BF90
extern "C" void DirtyDnasShutdown(void)
{
    B3_RETAIL_FRAME(0x10);
    DirtyElfUnload(&D_01EBE328);
}
