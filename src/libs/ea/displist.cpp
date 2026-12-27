// EA DirtySock DispList, EE side (retail 0x40A058-0x40A7F0): the lobby's display lists -- an unordered set of data
// pointers, each held in a one-word slot, with an index the owner filters and sorts (rooms, users, games, ranks: the
// game's lobby pages read them through DispListIndex / DispListCount). Written from the retail asm (decomp
// assembly/asm/ea/dirtysock.s); names are the decomp's (EA's), the fields' [L]. Checked against retail in
// tests/test_ea.cpp.
//
// Slots come in blocks from LobbyAlloc: word 0 links the blocks, the last word is -1, the words between are slots;
// a free slot's word links the free list. The index (count + available entries, 8 bytes each: DispListOrder puts the
// entries the filter rejects after the end before moving them down) holds slot pointers: the entries that pass the
// filter first (shown of them), sorted, then the rest.
#include "ea/dirtysock.h"

// Adds a block of slots: size of them, or (with grow > 0) grow percent of the count, the average of that and size when
// size is set; at least 2. Returns the slots added, 0 when the block's allocation fails. (The index's allocation is
// not checked [C 0x40A18C: kept].)
// 0x0040A058
extern "C" int DispListExpand(DispList *d)
{
    void **block;
    void **p;
    int n, bytes, k;
    if (d->grow > 0) {
        if (d->size == 0)
            n = d->count * 100 / d->grow;
        else
            n = (d->size + d->count * 100 / d->grow) / 2;
    } else {
        n = d->size;
        if (!(0 < n))
            n = 1;
    }
    if (!(1 < n))
        n = 2;
    n += 2;
    bytes = n * 4;
    block = (void **)LobbyAlloc(bytes);
    if (!block)
        return 0;
    memset(block, 0, bytes);
    k = 1;
    block[0] = (void *)d->blocks;
    *(int *)((char *)block + bytes - 4) = -1;
    d->blocks = block;
    if (block[1] == 0) {
        p = block + 1;
        do {
            *p = (void *)d->free;
            d->free = p;
            p++;
            k++;
        } while (*p == 0);
    }
    d->avail = d->avail - 1 + k;
    p = (void **)LobbyAlloc((d->count + d->avail) << 3);
    if (d->index) {
        memcpy(p, d->index, d->count << 2);
        func_0033C890(d->index);
    }
    d->index = (void ***)p;
    return k - 1;
}

// LobbyMSort's comparison: the sort function on the two entries' data.
// 0x0040A1E0
extern "C" int DispListCompare(DispList *d, void ***a, void ***b)
{
    return d->sort(d->sort_ref, d->sort_arg, **a, **b);
}

// A list whose first block has first slots; later blocks: size slots, or grow percent of the count.
// 0x0040A218
extern "C" DispList *DispListCreate(int first, int size, int grow)
{
    DispList *d = (DispList *)LobbyAlloc(0x44);
    memset(d, 0, 0x44);
    d->size = first;
    DispListExpand(d);
    d->size = size;
    d->grow = grow;
    return d;
}

// 0x0040A290
extern "C" void DispListDestroy(DispList *d)
{
    void **p;
    while (d->blocks) {
        p = d->blocks;
        d->blocks = (void **)p[0];
        func_0033C890(p);
    }
    func_0033C890(d->index);
    func_0033C890(d);
}

// Drops every entry (their slots back to the free list).
// 0x0040A2E8
extern "C" void DispListClear(DispList *d)
{
    void **e;
    int i;
    for (i = 0; i < d->count; i++) {
        e = d->index[i];
        *e = (void *)d->free;
        d->free = e;
    }
    d->changed = 1;
    d->avail = d->avail + d->count;
    d->shown = 0;
    d->count = 0;
}

// Adds data in a new slot (at the index's end) and returns the slot, 0 when no slot can be had. The list counts as
// changed unless a filter is set and rejects the data.
// 0x0040A350
extern "C" void **DispListAdd(DispList *d, void *data)
{
    void **e;
    if (!d->free) {
        if (!(DispListExpand(d) > 0))
            return 0;
    }
    e = d->free;
    d->free = (void **)*e;
    *e = data;
    d->index[d->count] = e;
    d->count = d->count + 1;
    d->avail = d->avail - 1;
    if (d->filt) {
        if (!(d->filt(d->filt_ref, d->filt_arg, *e) > 0))
            return e;
    }
    d->changed = d->changed + 1;
    return e;
}

// Puts data in the slot. Changed when there is no filter, the data is the same, or the old or new data passes it.
// 0x0040A410
extern "C" void DispListSet(DispList *d, void **e, void *data)
{
    if (d->filt) {
        if (*e != data) {
            if (!(d->filt(d->filt_ref, d->filt_arg, *e) > 0)) {
                if (!(d->filt(d->filt_ref, d->filt_arg, data) > 0)) {
                    *e = data;
                    return;
                }
            }
        }
    }
    d->changed = d->changed + 1;
    *e = data;
}

// 0x0040A4A0
extern "C" void *DispListGet(DispList *d, void **e)
{
    (void)d;
    if (!e)
        return 0;
    return *e;
}

// Removes the index's i-th entry (i below the count; a negative i is not checked [C: kept]) and returns its data, 0
// when there is none.
// 0x0040A4B8
extern "C" void *DispListDelByIndex(DispList *d, int i)
{
    void **e;
    void *data;
    if (!(i < d->count))
        return 0;
    e = d->index[i];
    if (!e)
        return 0;
    if (i < d->shown) {
        d->shown = d->shown - 1;
        d->changed = d->changed + 1;
    }
    d->count = d->count - 1;
    for (; i < d->count; i++)
        d->index[i] = d->index[i + 1];
    data = *e;
    *e = (void *)d->free;
    d->free = e;
    d->avail = d->avail + 1;
    return data;
}

// Removes the entry of slot e (DispListAdd's result); its data, or 0.
// 0x0040A568
extern "C" void *DispListDel(DispList *d, void **e)
{
    int i = 0;
    void ***p;
    if (d->count > 0) {
        p = d->index;
        if (*p != e) {
            i = 1;
            for (;;) {
                if (!(i < d->count))
                    break;
                p++;
                if (*p == e)
                    break;
                i++;
            }
        }
    }
    return DispListDelByIndex(d, i);
}

// 0x0040A5C8
extern "C" int DispListCount(DispList *d)
{
    return d->count;
}

// The entries that passed the filter at the last DispListOrder.
// 0x0040A5D0
extern "C" int func_0040A5D0(DispList *d)
{
    return d->shown;
}

// The index's i-th data (0 for no list or an i out of range).
// 0x0040A5D8
extern "C" void *DispListIndex(DispList *d, int i)
{
    if (!d || i < 0 || !(i < d->count))
        return 0;
    return *d->index[i];
}

// The sort function: sort(ref, arg, a, b) on two entries' data, as a compare function's sign.
// 0x0040A618
extern "C" void DispListSort(DispList *d, void *ref, void *arg, int (*sort)(void *, void *, void *, void *))
{
    if (d->count > 0)
        d->changed = 1;
    d->sort = sort;
    d->sort_ref = ref;
    d->sort_arg = arg;
}

// The filter: filt(ref, arg, data) > 0 shows the entry.
// 0x0040A638
extern "C" void DispListFilt(DispList *d, void *ref, void *arg, int (*filt)(void *, void *, void *))
{
    if (d->count > 0)
        d->changed = 1;
    d->filt = filt;
    d->filt_ref = ref;
    d->filt_arg = arg;
}

// Marks the list changed (when inc); whether it is.
// 0x0040A658
extern "C" int DispListChange(DispList *d, int inc)
{
    if (inc)
        d->changed = d->changed + 1;
    return 0 < d->changed;
}

// The same for the dirty count.
// 0x0040A678
extern "C" int DispListDirty(DispList *d, int inc)
{
    if (inc)
        d->dirty = d->dirty + 1;
    return 0 < d->dirty;
}

// Brings the index up to date: 0 when nothing changed, 1 when only dirty (cleared), else filters (the shown entries
// first, in their order, then the rest), sorts the shown ones (LobbyMSort) and returns 2.
// 0x0040A698
extern "C" int DispListOrder(DispList *d)
{
    void ***out;
    void ***rej;
    void ***p;
    void ***base;
    if (d->changed + d->dirty == 0)
        return 0;
    if (d->changed == 0) {
        d->dirty = 0;
        return 1;
    }
    out = d->index;
    rej = out + d->count;
    p = out;
    base = out;
    if (out != rej) {
        do {
            if (d->filt && !(d->filt(d->filt_ref, d->filt_arg, **p) > 0)) {
                *rej = *p;
                rej++;
            } else {
                *out = *p;
                out++;
            }
            p++;
            base = d->index;
        } while (p != d->index + d->count);
    }
    d->shown = (int)(out - base);
    for (p = base + d->count; p != rej; p++, out++)
        *out = *p;
    d->count = (int)(out - d->index);
    if (d->sort)
        LobbyMSort(d, d->index, d->shown, 4, DispListCompare);
    d->dirty = 0;
    d->changed = 0;
    return 2;
}

// the decision.
// 0x0040A7E0
extern "C" void func_0040A7E0(DispList *d, void *data)
{
    d->data = data;
}

// 0x0040A7E8
extern "C" void *DispListDataGet(DispList *d)
{
    return d->data;
}
