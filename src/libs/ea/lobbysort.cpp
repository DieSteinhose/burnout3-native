// EA DirtySock LobbyMSort (retail 0x40DB50): the lobby's stable merge sort, which DispListOrder sorts its shown
// entries with. Written from the retail asm (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp.
// Checked against retail in tests/test_ea.cpp.
//
// [C] It finds the runs that do not descend (cmp(ref, a, b) > 0 between neighbours starts a new run), merges them
// pairwise in passes between two arrays of element addresses (a tie takes the left run's element, so equal elements
// keep their order), then moves the elements into place by following the permutation's cycles through one element of
// scratch. Up to 0x1FF elements the run lengths and the two address arrays are on the stack, and an element of up to
// 0x400 bytes is kept on the stack; above that they come from LobbyAlloc. The stack frame is retail's (its buffers at
// retail's offsets), as 0x1FF elements of 0x1FF runs write the runs' end marker over the first array's address [C
// 0x40DC8C: sp+0x800; kept].
#include "ea/dirtysock.h"

// 0x0040DB50
extern "C" void LobbyMSort(void *ref, void *base, int count, int size, int (*cmp)(void *, void *, void *))
{
    B3_RETAIL_FRAME(0x1D00);
    int *stackruns = B3_FRAME_LOCAL(int, 0x0);                  // [C sp+0x000: run lengths, two zeros end them]
    unsigned int *bufs = B3_FRAME_LOCAL(unsigned int, 0x800);   // [C sp+0x800: the two address arrays]
    unsigned int *buf0 = B3_FRAME_LOCAL(unsigned int, 0x810);   // [C sp+0x810, sp+0x1010: the arrays up to 0x1FF]
    unsigned int *buf1 = B3_FRAME_LOCAL(unsigned int, 0x1010);
    unsigned int *tmp0 = B3_FRAME_LOCAL(unsigned int, 0x1810);  // [C sp+0x1810: one element]
    unsigned int b = (unsigned int)base;
    unsigned int e, end, v;
    unsigned int *p, *src, *dst, *l, *lend, *r, *rend;
    unsigned int *tmp;
    int *runs, *w, *rd;
    int pass, a1, a2, total, i, j, cur;
    if (count < 2)
        return;
    if (count < 0x200) {
        bufs[0] = (unsigned int)buf0;
        runs = stackruns;
        bufs[1] = (unsigned int)buf1;
    } else {
        runs = (int *)LobbyAlloc(count << 2);
        bufs[0] = (unsigned int)LobbyAlloc(count << 2);
        bufs[1] = (unsigned int)LobbyAlloc(count << 2);
    }
    if (size < 0x401)
        tmp = tmp0;
    else
        tmp = (unsigned int *)LobbyAlloc(size);
    // the runs, and the elements' addresses in the first array
    p = (unsigned int *)bufs[0];
    e = b + size;
    end = b + count * size;
    p[0] = b;
    w = runs;
    w[0] = 1;
    if (e != end) {
        do {
            if (cmp(ref, (void *)*p, (void *)e) > 0) {
                w++;
                *w = 1;
            } else {
                *w = *w + 1;
            }
            p++;
            *p = e;
            e += size;
        } while (e != end);
    }
    w++;
    w[1] = 0;
    w[0] = 0;
    // the merge passes: each merges the runs pairwise from one array into the other
    pass = 0;
    if (runs[1] != 0) {
        do {
            src = (unsigned int *)bufs[pass & 1];
            dst = (unsigned int *)bufs[(pass & 1) ^ 1];
            a1 = runs[0];
            a2 = runs[1];
            pass++;
            w = runs;
            rd = runs + 2;
            l = src;
            lend = src + a1;
            r = lend;
            rend = r + a2;
            while (a1 != 0) {
                total = a1 + a2;
                if (l != lend) {
                    do {
                        if (r != rend && cmp(ref, (void *)*l, (void *)*r) > 0) {
                            v = *r;
                            r++;
                        } else {
                            v = *l;
                            l++;
                        }
                        *dst = v;
                        dst++;
                    } while (l != lend);
                }
                while (r != rend) {
                    *dst = *r;
                    r++;
                    dst++;
                }
                *w = total;
                l = rend;
                w++;
                a1 = rd[0];
                a2 = rd[1];
                rd += 2;
                lend = l + a1;
                r = lend;
                rend = r + a2;
            }
            w[1] = 0;
            w[0] = 0;
        } while (runs[1] != 0);
    }
    // the elements into their places, cycle by cycle (an address is cleared once its element has moved)
    if (pass != 0) {
        p = (unsigned int *)bufs[pass & 1];
        for (i = 0; i < count; i++) {
            if (p[i] == 0)
                continue;
            memcpy(tmp, (void *)p[i], size);
            j = (int)(p[i] - b) / size;
            cur = i;
            while (j != i) {
                memcpy((void *)p[cur], (void *)p[j], size);
                p[cur] = 0;
                cur = j;
                j = (int)(p[cur] - b) / size;
            }
            memcpy((void *)p[cur], tmp, size);
            p[cur] = 0;
        }
    }
    if (runs != stackruns) {
        func_0033C890(runs);
        func_0033C890((void *)bufs[0]);
        func_0033C890((void *)bufs[1]);
    }
    if (tmp != tmp0)
        func_0033C890(tmp);
}
