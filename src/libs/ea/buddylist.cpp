// EA DirtySock's list wrappers of BuddyApi / HLBApi (retail 0x416BC0-0x416D40): the buddy and message lists are
// DispLists the roster code reaches through these, and the roster's change signal. Written from the retail asm (decomp
// assembly/asm/ea/dirtysock.s); none of it is matched in the decomp. Tags: [C] read in the asm. Checked against retail
// in tests/test_ea.cpp.
#include "ea/dirtysock.h"

// The roster (its callback and argument, and the changed flag) told the list changed: flag 1, then its callback (the
// roster, 5, 0, its argument). [C] The flag is stored before the roster is tested: a null one writes address 0x40.
// 0x00416BC0
extern "C" void _signalBuddyListChanged(BuddyRoster *r)
{
    B3_RETAIL_FRAME(0x10);
    r->changed = 1;
    if (r == 0)
        return;
    if (r->cb)
        r->cb(r, 5, 0, r->arg);
}

// A list of 5 slots a block, flagged to be ordered.
// 0x00416BF8
extern "C" DispList *_listCreate(void)
{
    B3_RETAIL_FRAME(0x20);
    DispList *d = DispListCreate(5, 5, 0);
    DispListDirty(d, 1);
    return d;
}

// 0x00416C38
extern "C" int _listGetCount(DispList *d)
{
    B3_RETAIL_FRAME(0x10);
    return DispListCount(d);
}

// Does the list need ordering (DispListOrder's count above 0)?
// 0x00416C58
extern "C" int _listIsDirty(DispList *d)
{
    B3_RETAIL_FRAME(0x10);
    return 0 < DispListOrder(d);
}

// 0x00416C78
extern "C" void _listDestroy(DispList *d)
{
    B3_RETAIL_FRAME(0x10);
    DispListDestroy(d);
}

// An item added to the list (0 for no list).
// 0x00416C98
extern "C" void **_listItemAdd(DispList *d, void *data)
{
    B3_RETAIL_FRAME(0x10);
    if (d == 0)
        return 0;
    return DispListAdd(d, data);
}

// 0x00416CC0
extern "C" void *_listItemGetByIndex(DispList *d, int i)
{
    B3_RETAIL_FRAME(0x10);
    return DispListIndex(d, i);
}

// Item i removed (none for a negative index); the owner's free function (ops +4) is called on the word at item +0x14
// (what the item owns), then on the item.
// 0x00416CE0
extern "C" void _listItemDestroy(BuddyListOps *ops, DispList *d, int i)
{
    B3_RETAIL_FRAME(0x30);
    unsigned char *item;
    if (i < 0)
        return;
    item = (unsigned char *)DispListDelByIndex(d, i);
    if (item == 0)
        return;
    ops->free(*(void **)(item + 0x14));
    ops->free(item);
}
