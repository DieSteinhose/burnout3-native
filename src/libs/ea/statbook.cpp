// EA DirtySock LobbyApi's statbook (retail 0x40DF40-0x40E8E0): the ranking tables the game's lobby class reads
// (CGtLobbyPS2DirtySock::Prepare 0x33C000 creates one, its Update 0x33B1B0 asks a row's state each frame): a view
// (`sviw` VIEW=<name>: the columns) and rows (`sdta` PERS=<persona> SLOT=<row>: the row's stats). Written from the
// retail asm (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the asm, [L],
// [G]. Checked against retail in tests/test_ea.cpp.
//
// Retail's kept [C]: the view's reply allocates N * 0x88 bytes, N column records of 0x68 then N * 0x20 bytes, and
// gives row k the buffer at +k * 0x20 of that last part, so a row of N stats (0x20 bytes each) overlaps the next rows'
// buffers, and rows from N on (the statbook has up to 0x3FF) point past the allocation.
#include "ea/dirtysock.h"

extern char D_004CFBE8[];   // "_LobbyStatbookViewCb: incorrectly triggered in state %d\n"
extern char D_004CFC28[];   // "_LobbyStatbookViewCb: unexpected error %x\n"
extern char D_004CFC58[];   // "_LobbyStatbookViewCb: LobbyAlloc failed\n"
extern char D_004CFC88[];   // "_LobbyStatbookViewCb: expected %d found %d\n"
extern char D_004CFCB8[];   // "_LobbyStatbookRowCb: incorrectly triggered in state %d\n"
extern char D_004CFCF0[];   // "_LobbyStatbookRowCb: unexpected error %x\n"
extern char D_004CFD20[];   // "_LobbyStatbookRowCb: expected slot %u got %u\n"
extern char D_004CFD50[];   // "_LobbyStatbookRowCb: expected %u stats found %u\n"
extern char D_004CFD88[];   // "_LobbyStatbookCreate: uSlots %u is out of range\n"
extern char D_004E2358[];   // "N"
extern char D_004E2360[];   // "NAMES"
extern char D_004E2368[];   // "DESCS"
extern char D_004E2370[];   // "PARAMS"
extern char D_004E2378[];   // "WIDTHS"
extern char D_004E2380[];   // ""
extern char D_004E2388[];   // "SLOT"
extern char D_004E2390[];   // "STATS"
extern char D_004E2398[];   // "VIEW"
extern char D_004E23A0[];   // "PERS"

extern "C" int atoi(const char *s);

// Each row's buffer: row k at base + k * 0x20.
// 0x0040DF40
extern "C" void func_0040DF40(LobbyStatbook *sb, unsigned char *base)
{
    int i;
    for (i = 0; i != sb->nrows; i++) {
        sb->rows[i].data = base;
        base += 0x20;
    }
}

// The `sviw` reply: the columns (N of them; NAMES, DESCS, PARAMS, WIDTHS as comma lists), or the error.
// 0x0040DF78
extern "C" void _LobbyStatbookViewCb(LobbyApiRef *ref, LobbyEvent *ev, void *arg)
{
    B3_RETAIL_FRAME(0xC0);
    LobbyStatbook *sb = (LobbyStatbook *)arg;
    char *tmp = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    char *names, *descs, *params, *widths, *data;
    unsigned char *col, *cols;
    int code, n, i;
    (void)ref;
    if (!(sb->pending & 1)) {
        func_00400530(D_004CFBE8, sb->pending);
        return;
    }
    sb->pending = sb->pending ^ 1;
    code = ev->code;
    if (code == 0x6F766572) {   // 'over'
        sb->result = -1;
        return;
    }
    if (0x6F766572 < code) {
        if (code == 0x74696D65) {   // 'time'
            sb->result = -7;
            return;
        }
        if (code == 0x75766977) {   // 'uviw'
            sb->result = -2;
            return;
        }
    } else {
        if (code == 0x64626572) {   // 'dber'
            sb->result = -1;
            return;
        }
    }
    if (code != 0) {
        func_00400530(D_004CFC28, code);
        sb->result = -1;
        return;
    }
    data = (char *)ev->data;
    n = TagFieldGetNumber(TagFieldFind(data, D_004E2358), 0);
    if (sb->cols)
        func_0033C890(sb->cols);
    cols = (unsigned char *)LobbyAlloc(n * 0x88);
    if (!cols) {   // (sb->cols keeps the block freed above: retail's)
        func_00400530(D_004CFC58);
        sb->result = -1;
        return;
    }
    sb->cols = cols;
    func_0040DF40(sb, cols + n * 0x68);
    names = TagFieldFind(data, D_004E2360);
    descs = TagFieldFind(data, D_004E2368);
    params = TagFieldFind(data, D_004E2370);
    widths = TagFieldFind(data, D_004E2378);
    for (i = 0; i != n;) {
        col = sb->cols + i * 0x68;
        if (TagFieldGetDelim(names, (char *)(col + 8), 0x30, D_004E2380, i, ',') <= 0 || col[8] == 0)
            break;
        if (TagFieldGetDelim(descs, (char *)(col + 0x38), 0x30, D_004E2380, i, ',') <= 0 || col[0x38] == 0)
            break;
        if (TagFieldGetDelim(params, tmp, 0x14, D_004E2380, i, ',') <= 0 || tmp[0] == 0)
            break;
        *(int *)col = atoi(tmp);
        if (TagFieldGetDelim(widths, tmp, 0x14, D_004E2380, i, ',') <= 0 || tmp[0] == 0)
            break;
        i++;
        *(int *)(col + 4) = atoi(tmp);
    }
    if (n != i)
        func_00400530(D_004CFC88, n, i);
    sb->ncols = (unsigned short)i;
    sb->flags = sb->flags | 2;
    sb->result = 0;
}

// The `sdta` reply: the asked row's stats (STATS, a comma list, one per column), or the error.
// 0x0040E268
extern "C" void _LobbyStatbookRowCb(LobbyApiRef *ref, LobbyEvent *ev, void *arg)
{
    B3_RETAIL_FRAME(0x70);
    LobbyStatbook *sb = (LobbyStatbook *)arg;
    LobbyStatbookRow *row;
    char *data, *stats;
    unsigned char *p;
    int code, slot, i;
    (void)ref;
    if (!(sb->pending & 2)) {
        func_00400530(D_004CFCB8, sb->pending);
        return;
    }
    sb->pending = sb->pending ^ 2;
    code = ev->code;
    if (code == 0x69706572) {   // 'iper'
        sb->result = -3;
        return;
    }
    if (0x69706572 < code) {
        if (code == 0x6F766572) {   // 'over'
            sb->result = -1;
            return;
        }
        if (code == 0x74696D65) {   // 'time'
            sb->result = -7;
            return;
        }
    } else {
        if (code == 0x64626572) {   // 'dber'
            sb->result = -1;
            return;
        }
    }
    if (code != 0) {
        func_00400530(D_004CFCF0, code);
        sb->result = -1;
        return;
    }
    data = (char *)ev->data;
    slot = TagFieldGetNumber(TagFieldFind(data, D_004E2388), -1);
    if (slot != sb->row) {
        func_00400530(D_004CFD20, sb->row, slot);
        return;
    }
    stats = TagFieldFind(data, D_004E2390);
    row = &sb->rows[slot];
    for (i = 0; i != sb->ncols; i++) {
        p = row->data + i * 0x20;
        if (TagFieldGetDelim(stats, (char *)p, 0x20, D_004E2380, i, ',') <= 0 || p[0] == 0)
            break;
    }
    if (sb->ncols != i)
        func_00400530(D_004CFD50, sb->ncols, i);
    row->loaded = 1;
    sb->result = 0;
}

// A statbook of nrows rows (1-0x3FF; otherwise 10, with a warning) for the lobby ref; 0 when the allocation fails.
// 0x0040E440
extern "C" LobbyStatbook *_LobbyStatbookCreate(LobbyApiRef *ref, int nrows)
{
    B3_RETAIL_FRAME(0x50);
    LobbyStatbook *sb;
    if (!((unsigned int)(nrows - 1) < 0x400)) {
        func_00400530(D_004CFD88, nrows);
        nrows = 10;
    }
    sb = (LobbyStatbook *)LobbyAlloc((nrows << 3) + 0x2C);
    if (!sb)
        return 0;
    sb->ref = ref;
    sb->flags = 0;
    sb->pending = 0;
    sb->result = 0;
    memset(sb->view, 0, 0xC);
    sb->cols = 0;
    sb->rows = (LobbyStatbookRow *)((unsigned char *)sb + 0x2C);
    memset(sb->rows, 0, nrows << 3);
    sb->nrows = (unsigned short)nrows;
    sb->ncols = 0;
    sb->row = 0;
    return sb;
}

// 0x0040E500
extern "C" void func_0040E500(LobbyStatbook *sb)
{
    sb->pending = 0;
}

// The statbook freed (its columns too).
// 0x0040E508
extern "C" void func_0040E508(LobbyStatbook *sb)
{
    B3_RETAIL_FRAME(0x20);
    func_0033C890(sb->cols);
    func_0033C890(sb);
}

// Asks for the view name (`sviw`), unless it is the one loaded or a view request is outstanding (0); -6 while a row
// request is.
// 0x0040E538
extern "C" int func_0040E538(LobbyStatbook *sb, char *name)
{
    B3_RETAIL_FRAME(0x50);
    char *buf = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    if (sb->flags & 2) {
        if (strcmp(name, sb->view) == 0)
            return 0;
        sb->flags = sb->flags & ~2;
    }
    if (sb->pending == 1 && sb->result == 0)
        return 0;
    if (sb->pending == 2)
        return -6;
    buf[0] = 0;
    TagFieldSetString(buf, 0x20, D_004E2398, name);
    sb->result = 0;
    sb->ncols = 0;
    sb->pending = 1;
    strncpy(sb->view, name, 0xB);
    memset(sb->rows, 0, sb->nrows << 3);
    LobbyApiRequestCB(sb->ref, 0x73766977, buf, 0x0040DF78u /* _LobbyStatbookViewCb */, sb);   // 'sviw'
    return 0;
}

// Asks for row's stats (`sdta`) of persona name (empty: the own persona): -4 no view, -6 a row request outstanding,
// -5 no such row.
// 0x0040E638
extern "C" int func_0040E638(LobbyStatbook *sb, unsigned int row, char *name)
{
    B3_RETAIL_FRAME(0x70);
    char *buf = B3_FRAME_LOCAL(char, 0);   // [C sp+0x00]
    if (!(sb->flags & 2))
        return -4;
    if (sb->pending & 2)
        return -6;
    if (!(row < sb->nrows))
        return -5;
    buf[0] = 0;
    if (name[0] == 0)
        name = (char *)LobbyApiInfoPtr(sb->ref, 0x70657273);   // 'pers'
    TagFieldSetString(buf, 0x40, D_004E23A0, name);
    TagFieldSetNumber(buf, 0x40, D_004E2388, (int)row);
    sb->result = 0;
    sb->pending = 2;
    sb->row = (unsigned short)row;
    sb->rows[row].loaded = 0;
    LobbyApiRequestCB(sb->ref, 0x73647461, buf, 0x0040E268u /* _LobbyStatbookRowCb */, sb);   // 'sdta'
    return 0;
}

// A row's state: the last error, else 1 when loaded (0 not yet); -5 no such row.
// 0x0040E738
extern "C" int func_0040E738(LobbyStatbook *sb, unsigned int row)
{
    if (!(row < sb->nrows))
        return -5;
    if (sb->result)
        return sb->result;
    return sb->rows[row].loaded;
}

// Column col's name (0 past the columns).
// 0x0040E770
extern "C" char *func_0040E770(LobbyStatbook *sb, unsigned int col)
{
    if (!(col < sb->ncols))
        return 0;
    return (char *)(sb->cols + col * 0x68 + 8);
}

// Column col's description.
// 0x0040E7A0
extern "C" char *func_0040E7A0(LobbyStatbook *sb, unsigned int col)
{
    if (!(col < sb->ncols))
        return 0;
    return (char *)(sb->cols + col * 0x68 + 0x38);
}

// Column col's parameter (PARAMS).
// 0x0040E7D0
extern "C" int func_0040E7D0(LobbyStatbook *sb, unsigned int col)
{
    if (!(col < sb->ncols))
        return 0;
    return *(int *)(sb->cols + col * 0x68);
}

// A loaded row's stat col (copied to out when out is given, up to outlen); 0 when there is none.
// 0x0040E800
extern "C" char *func_0040E800(LobbyStatbook *sb, unsigned int row, unsigned int col, char *out, int outlen)
{
    B3_RETAIL_FRAME(0x20);
    char *p;
    if (!(row < sb->nrows) || !sb->rows[row].loaded || !(col < sb->ncols))
        return 0;
    p = (char *)(sb->rows[row].data + col * 0x20);
    if (out)
        strncpy(out, p, outlen);
    return p;
}

// Column col's width (WIDTHS).
// 0x0040E880
extern "C" int func_0040E880(LobbyStatbook *sb, unsigned int col)
{
    if (!(col < sb->ncols))
        return 0;
    return *(int *)(sb->cols + col * 0x68 + 4);
}

// The view's state: its column count once loaded, 0 while flag 1 is set, else the last error.
// 0x0040E8B0
extern "C" int func_0040E8B0(LobbyStatbook *sb)
{
    if (sb->flags & 2)
        return sb->ncols;
    if (sb->flags & 1)
        return 0;
    return sb->result;
}
