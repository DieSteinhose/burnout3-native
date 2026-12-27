// EA DirtySock Hasher, EE side (retail 0x40A7F0-0x40B100): the lobby's hash tables, keyed by text (HashStr*, the
// compare function a table's own: func_0040AB38 by default) or by number (HashNum*), each entry holding one data
// pointer. Written from the retail asm (decomp assembly/asm/ea/dirtysock.s); names are the decomp's (EA's), the
// fields' [L]. Checked against retail in tests/test_ea.cpp.
#include "ea/dirtysock.h"

extern unsigned char D_004CF8A8[];   // func_0040AB38's byte classes: 1 skipped, else compared (case folded) [C]

// A table of buckets (at least 16) with room for entries (at least 1).
// 0x0040A7F0
extern "C" Hasher *HasherCreate(int entries, int buckets)
{
    Hasher *h;
    int n = 1, nb = 16;
    if (0 < entries)
        n = entries;
    if (15 < buckets)
        nb = buckets;
    h = (Hasher *)LobbyAlloc(0x24);
    memset(h, 0, 0x24);
    h->nbuckets = nb;
    h->buckets = (HashEntry **)LobbyAlloc(nb << 2);
    memset(h->buckets, 0, h->nbuckets << 2);
    h->cmp = func_0040AB38;   // (its parameters are unsigned char *)
    if (n > 0)
        HasherExpand(h, n);
    return h;
}

// 0x0040A898
extern "C" void HasherDestroy(Hasher *h)
{
    void **p;
    while (h->blocks) {
        p = h->blocks;
        h->blocks = (void **)p[0];
        func_0033C890(p);
    }
    func_0033C890(h->buckets);
    func_0033C890(h);
}

// The text keys' compare function.
// 0x0040A8F0
extern "C" void func_0040A8F0(Hasher *h, int (*cmp)(void *, void *))
{
    h->cmp = cmp;
}

// Empties the table (the entries back to the free list).
// 0x0040A8F8
extern "C" void func_0040A8F8(Hasher *h)
{
    HashEntry *e;
    int i;
    h->count = 0;
    for (i = 0; i < h->nbuckets; i++) {
        while ((e = h->buckets[i]) != 0) {
            h->buckets[i] = e->next;
            e->next = h->free;
            h->free = e;
        }
    }
}

// Adds a block of n (at least 1) entries to the free list: n, or -1 when the allocation fails.
// 0x0040A978
extern "C" int HasherExpand(Hasher *h, int n)
{
    int k = 1, size;
    HashEntry *e, *end;
    void **block;
    if (0 < n)
        k = n;
    k = k + 1;
    size = k * 12;
    block = (void **)LobbyAlloc(size);
    if (!block)
        return -1;
    end = (HashEntry *)((char *)block + size);
    e = (HashEntry *)((char *)block + 12);
    block[0] = (void *)h->blocks;
    h->blocks = block;
    for (; e != end; e++) {
        e->next = h->free;
        h->free = e;
    }
    return k - 1;
}

// Takes one entry out (from the bucket at the cursor, moving it on to the next filled one) and returns its data; 0
// when the table is empty.
// 0x0040AA18
extern "C" void *HasherFlush(Hasher *h)
{
    HashEntry *e;
    HashEntry **b;
    if (h->count == 0)
        return 0;
    if (h->buckets[h->cursor] == 0) {
        b = h->buckets;
        do {
            h->cursor = (h->cursor + 1) % h->nbuckets;
        } while (b[h->cursor] == 0);
    }
    e = h->buckets[h->cursor];
    h->buckets[h->cursor] = e->next;
    e->next = h->free;
    h->free = e;
    h->count = h->count - 1;
    return e->data;
}

// 0x0040AAC0
extern "C" int func_0040AAC0(Hasher *h)
{
    return h->count;
}

// The bucket of a text key: over its bytes above 0x20 (signed: high bytes skipped), hash * 0x83 + (byte & 0x5F).
// 0x0040AAC8
extern "C" int HashStrHash(Hasher *h, char *key)
{
    unsigned int hash = 0;
    signed char c;
    while ((c = *key) != 0) {
        key++;
        if (!(c < 0x21))
            hash = hash * 0x83 + ((unsigned char)c & 0x5F);
    }
    return (int)(hash & 0x7FFFFFFF) % h->nbuckets;
}

// The default text compare: both texts read past bytes of class 1, the classes compared; 0 when equal to the end.
// 0x0040AB38
extern "C" int func_0040AB38(unsigned char *a, unsigned char *b)
{
    int ca, cb;
    for (;;) {
        do {
            ca = D_004CF8A8[*a];
            a++;
        } while (ca == 1);
        do {
            cb = D_004CF8A8[*b];
            b++;
        } while (cb == 1);
        if (ca - cb != 0)
            return ca - cb;
        if (ca == 0)
            return 0;
    }
}

// Adds key -> data (a duplicate key is added again, in front): 1, or -1 when no entry can be had.
// 0x0040ABB0
extern "C" int HashStrAdd(Hasher *h, char *key, void *data)
{
    int i = HashStrHash(h, key);
    HashEntry *e;
    if (!h->free) {
        if (!(HasherExpand(h, (h->count * 3 + 10) / 2) > 0))
            return -1;
    }
    e = h->free;
    h->free = e->next;
    e->key = (unsigned int)key;
    e->data = data;
    e->next = h->buckets[i];
    h->buckets[i] = e;
    h->count = h->count + 1;
    return 1;
}

// Replaces the data of key's first entry: the old data, or 0 when there is none.
// 0x0040AC78
extern "C" void *HashStrReplace(Hasher *h, char *key, void *data)
{
    HashEntry *e = h->buckets[HashStrHash(h, key)];
    void *old;
    while (e) {
        if (h->cmp((void *)e->key, key) == 0) {
            old = e->data;
            e->data = data;
            return old;
        }
        e = e->next;
    }
    return 0;
}

// 0x0040AD08
extern "C" void *HashStrFind(Hasher *h, char *key)
{
    HashEntry *e = h->buckets[HashStrHash(h, key)];
    while (e) {
        if (h->cmp((void *)e->key, key) == 0)
            return e->data;
        e = e->next;
    }
    return 0;
}

// Removes key's first entry: its data, or 0.
// 0x0040AD88
extern "C" void *HashStrDel(Hasher *h, char *key)
{
    HashEntry **pp = &h->buckets[HashStrHash(h, key)];
    HashEntry *e;
    while ((e = *pp) != 0) {
        if (h->cmp((void *)e->key, key) == 0) {
            *pp = e->next;
            e->next = h->free;
            h->free = e;
            h->count = h->count - 1;
            return e->data;
        }
        pp = &e->next;
    }
    return 0;
}

// As HashStrAdd with a number key (its bucket: |key| % buckets; INT_MIN gives a negative bucket [C: kept]).
// 0x0040AE20
extern "C" int HashNumAdd(Hasher *h, int key, void *data)
{
    int k = key, i;
    HashEntry *e;
    if (k < 0)
        k = -k;
    i = k % h->nbuckets;
    if (!h->free) {
        if (!(HasherExpand(h, (h->count * 3 + 10) / 2) > 0))
            return -1;
    }
    e = h->free;
    h->free = e->next;
    e->key = (unsigned int)key;
    e->data = data;
    e->next = h->buckets[i];
    h->buckets[i] = e;
    h->count = h->count + 1;
    return 1;
}

// HashNumReplace [L].
// 0x0040AF00
extern "C" void *func_0040AF00(Hasher *h, int key, void *data)
{
    int k = key;
    HashEntry *e;
    void *old;
    if (k < 0)
        k = -k;
    for (e = h->buckets[k % h->nbuckets]; e; e = e->next) {
        if ((int)e->key == key) {
            old = e->data;
            e->data = data;
            return old;
        }
    }
    return 0;
}

// 0x0040AF68
extern "C" void *HashNumFind(Hasher *h, int key)
{
    int k = key;
    HashEntry *e;
    if (k < 0)
        k = -k;
    for (e = h->buckets[k % h->nbuckets]; e; e = e->next)
        if ((int)e->key == key)
            return e->data;
    return 0;
}

// 0x0040AFC0
extern "C" void *HashNumDel(Hasher *h, int key)
{
    int k = key;
    HashEntry **pp;
    HashEntry *e;
    if (k < 0)
        k = -k;
    pp = &h->buckets[k % h->nbuckets];
    while ((e = *pp) != 0) {
        if ((int)e->key == key) {
            *pp = e->next;
            e->next = h->free;
            h->free = e;
            h->count = h->count - 1;
            return e->data;
        }
        pp = &e->next;
    }
    return 0;
}

// 0x0040B038
extern "C" void HasherEnumInit(Hasher *h)
{
    h->enum_e = 0;
    h->enum_i = 0;
}

// The next entry of an enumeration: its data (and *key, when key is given), 0 at the end.
// 0x0040B048
extern "C" void *HasherEnum(Hasher *h, unsigned int *key)
{
    HashEntry *e = h->enum_e;
    HashEntry **b;
    int i, nb;
    if (!e) {
        i = h->enum_i;
        nb = h->nbuckets;
        if (!(i < nb))
            return 0;
        b = h->buckets;
        if (b[i] == 0) {
            do {
                i++;
                h->enum_i = i;
                if (!(i < nb))
                    return 0;
                b = h->buckets;
            } while (b[i] == 0);
        }
        if (!(i < h->nbuckets))
            return 0;
        h->enum_i = i + 1;
        h->enum_e = b[i];
        e = h->enum_e;
    }
    h->enum_e = e->next;
    if (key)
        *key = e->key;
    return e->data;
}
