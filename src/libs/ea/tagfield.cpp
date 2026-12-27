// EA DirtySock TagField (retail 0x40ED40-0x412080): the text records of the Aries lobby protocol. A record buffer is
// a run of fields "NAME=value" separated by the divider g_divider (a newline at start-up, func_0040F120 changes it),
// NUL-terminated. Written from the retail asm (decomp assembly/asm/ea/dirtysock.s); none of it is matched in the decomp.
// Tags: [C] read in the asm, [L] likely, [G] guess. Checked against retail in tests/test_ea.cpp (random buffers, both
// run from the same memory, every byte and the result compared).
//
// Tables [C ELF image]: to_upper (0x4D01C0) folds a-z to A-Z and keeps every other byte; cmp_name (0x4D02C0) maps a
// name character to its folded self (digits, letters, '_'), ':' and '=' to 1 (the end of a name), anything else to 0.
// Names compare through cmp_name in _TagFieldInsert and through to_upper in TagFieldFind; a field name ends at '=' or
// ':' (both accepted); one space after it is skipped by TagFieldFind.
#include "ea/dirtysock.h"

extern unsigned char to_upper[];   // 0x004D01C0, 256 bytes
extern unsigned char cmp_name[];   // 0x004D02C0, 256 bytes
extern signed char g_divider;      // 0x004E23A8: the field divider, '\n' in the image
extern char D_004E23B0[];          // "%s%d" (TagFieldFindIdx)
extern char D_004E23B8[];          // "~~" (TagFieldSkip: the skip marker's name)
extern char D_004E23C0[];          // "~~=\n" (func_0040F978: the skip marker)
extern char flag_encode[];         // 0x004D03C0: "@ABCDEFGHIJKLMNOPQRSTUVWXYZ0123" (bit k -> letter k)
extern char top_encode[];          // 0x004CFDC0, 256 bytes: the high hex digit of a byte
extern char btm_encode[];          // 0x004CFEC0, 256 bytes: the low hex digit
extern signed char flag_decode[];  // 0x004D03E0, 256 bytes: a flag letter's bit, negative for other bytes
extern unsigned char top_decode[]; // 0x004CFFC0, 256 bytes: a hex digit's value << 4
extern unsigned char btm_decode[]; // 0x004D00C0, 256 bytes: a hex digit's value
extern char D_004E23D0[];          // "" (TagFieldPrintf, TagFieldGetStructure)
extern char D_004E23C8[];          // "GS" (TagFieldSetCrypt / TagFieldGetCrypt: the default key)
extern int D_004D04E0[];           // dayspermonth: 12 ints for a leap year, then 12 for a common year
extern char D_004D0540[];          // "%d.%d.%d %d:%02d:%02d" (TagFieldSetEpoch)

// ---- the record helpers before TagField proper (retail 0x40E8E0-0x40ED3C)

// Reads up to maxdigits (256 when <= 0) decimal digits of str into *out (0 when there are none); returns the end.
// 0x0040E8E0
extern "C" char *_ParseNumber(char *str, int *out, int maxdigits)
{
    int n = maxdigits > 0 ? maxdigits : 256;
    unsigned char c = (unsigned char)*str;
    *out = 0;
    if ((unsigned char)(c - '0') >= 10)
        return str;
    for (;;) {
        *out = (int)((unsigned int)*out * 10u + (c & 0xF));   // [C mult: wraps]
        str++;
        c = (unsigned char)*str;
        n--;
        if ((unsigned char)(c - '0') >= 10 || n <= 0)
            return str;
    }
}

// The calendar date of secs seconds after 1970-01-01 00:00 (unsigned) into tm: sec, min, hour, mday, mon, year (since
// 1900), yday; isdst 0; wday not written. Returns tm. The year loop is glibc's offtime() step with days / 366 as the
// guess (+1 when that is no step) [C 0x40E9C0].
// 0x0040E948
extern "C" DirtyTm *_SecsToTime(DirtyTm *tm, unsigned int secs)
{
    int days = (int)(secs / 86400u);
    int rem = (int)(secs % 86400u);
    int year = 1970;
    int ylen;
    int *mlen;
    tm->sec = rem % 60;
    tm->min = (rem / 60) % 60;
    tm->hour = (rem / 60) / 60;
    for (;;) {
        if (year % 4 != 0)
            ylen = 365;
        else if (year % 100 != 0)
            ylen = 366;
        else if (year % 400 != 0)
            ylen = 365;
        else
            ylen = 366;
        if (days < ylen)
            break;
        int guess = year + days / 366;
        if (guess == year)
            guess++;
        int y1 = year - 1, g1 = guess - 1;
        int leaps_y = y1 / 4 - y1 / 100 + y1 / 400;
        int leaps_g = g1 / 4 - g1 / 100 + g1 / 400;
        days = days - (guess - year) * 365 + leaps_y - leaps_g;
        year = guess;
    }
    tm->year = year - 1900;
    tm->yday = days;
    tm->mon = 0;
    mlen = D_004D04E0 + (ylen & 1) * 12;   // dayspermonth: the leap year's row first
    while (days >= *mlen) {
        days -= *mlen;
        mlen++;
        tm->mon++;
    }
    tm->mday = days + 1;
    tm->isdst = 0;
    return tm;
}

// The seconds since 1970 of tm's date (year, mon, mday, hour, min, sec), found by bisection over the unsigned 32-bit
// range with _SecsToTime; 0 when no second has that date.
// 0x0040EB20
extern "C" unsigned int _TimeToSecs(DirtyTm *tm)
{
    DirtyTm t;
    unsigned int lo = 0, hi = 0xFFFFFFFFu, mid;
    int d;
    do {
        mid = (lo >> 1) + (hi >> 1) + (lo & hi & 1);
        _SecsToTime(&t, mid);
        d = t.year - tm->year;
        if (!d)
            d = t.mon - tm->mon;
        if (!d)
            d = t.mday - tm->mday;
        if (!d)
            d = t.hour - tm->hour;
        if (!d)
            d = t.min - tm->min;
        if (!d)
            d = t.sec - tm->sec;
        if (!d)
            return mid;
        if (d > 0)
            hi = mid - 1;
        else
            lo = mid + 1;
    } while (!(hi < lo));
    return 0;
}

// n bytes of src as 7-bit groups (low bits first), each byte with bit 7 set; returns the bytes written, or -1 when
// outlen is below (n * 8 + 6) / 7.
// 0x0040EC30
extern "C" int _EncodeBinary7(char *out, int outlen, unsigned char *src, int n)
{
    unsigned char *o = (unsigned char *)out;
    unsigned int acc = 0;
    int bits = 0;
    if (outlen < (n * 8 + 6) / 7)
        return -1;
    while (n-- != 0) {   // [C 0x40EC68: a negative n runs until it wraps]
        acc |= (unsigned int)*src++ << bits;
        bits += 8;
        while (bits >= 7) {
            *o++ = (unsigned char)(acc | 0x80);
            bits -= 7;
            acc >>= 7;
        }
    }
    if (bits > 0)
        *o++ = (unsigned char)(acc | 0x80);
    return (int)(o - (unsigned char *)out);
}

// The reverse of _EncodeBinary7: bytes of src while they have bit 7 set, up to outlen bytes out; returns the bytes
// written.
// 0x0040ECE0
extern "C" int _DecodeBinary7(char *out, int outlen, char *src)
{
    unsigned char *o = (unsigned char *)out;
    unsigned int acc = 0;
    int bits = 0;
    while ((signed char)*src < 0 && outlen > 0) {
        acc |= ((unsigned int)(unsigned char)*src & 0x7F) << bits;
        src++;
        bits += 7;
        if (bits >= 8) {
            *o++ = (unsigned char)acc;
            bits -= 8;
            acc >>= 8;
            outlen--;
        }
    }
    return (int)(o - (unsigned char *)out);
}

// Writes "name=" at out and returns the end; a null name writes nothing there but clears rec[0] [C 0x40ED48: the
// store goes to the first argument, not to out].
// 0x0040ED40
extern "C" char *_TagFieldNametag(char *rec, char *out, char *name)
{
    if (!name) {
        *rec = 0;
        return out;
    }
    while (*name)
        *out++ = *name++;
    *out++ = '=';
    return out;
}

// Puts the field text rec ("NAME=value", ended by any control character or NUL) into buf (len bytes): it replaces the
// field of the same name (names compared through cmp_name), else it goes at the end, after a divider if the buffer
// does not end with one (or with a control character). A name that starts with '~' is always appended. Returns the
// field's length (without its divider), 0 when the same text was there already, -1 when it does not fit (or buf / rec
// is null, or rec starts with a space or control character).
// 0x0040ED88
extern "C" int _TagFieldInsert(char *buf, int len, char *rec)
{
    unsigned char *b = (unsigned char *)buf;
    unsigned char *r = (unsigned char *)rec;
    unsigned char *pos;    // where the new field goes (s4)
    unsigned char *after;  // the end of what it replaces (s1): the old field and its divider
    unsigned char *p;
    int oldlen, newlen, grow;

    if (!b)
        return -1;
    if (!r || r[0] < 0x21)
        return -1;
    if ((signed char)r[0] == '~') {
        // appended without a search
        p = b;
        while (*p)
            p++;
        pos = after = p;
        if (p != b && p[-1] >= 0x20 && p[-1] != g_divider && p < b + len - 1) {   // [C 0x40EE34: lbu against lb]
            *p++ = (unsigned char)g_divider;
            *p = 0;
            pos = after = p;
        }
    } else {
        unsigned char *last = b + len - 1;
        p = b;
        for (;;) {
            if (!*p) {
                // not found: append
                if (p != b && p[-1] >= 0x20 && p[-1] != g_divider && p < last) {
                    *p++ = (unsigned char)g_divider;
                    *p = 0;
                }
                pos = after = p;
                break;
            }
            if (*p < 0x21) {
                p++;
                continue;
            }
            // a field starts at p; a name that starts with ':' or '=' is taken as a free slot here [C 0x40EEA4]
            unsigned char cb = cmp_name[*p];
            if (cb == 1) {
                pos = after = p;
                break;
            }
            unsigned char cr = cmp_name[(signed char)r[0]];   // [C 0x40EEB0: rec's byte sign-extended]
            if (cb == cr && cb >= 2) {
                int k = 1;
                for (;;) {
                    cr = cmp_name[(signed char)r[k]];
                    cb = cmp_name[p[k]];
                    if (cb != cr || cb < 2)
                        break;
                    k++;
                }
            }
            if (cb + cr == 2) {
                // the same name: replace from p to past its divider
                pos = p;
                after = p;
                while (*after >= 0x20)
                    after++;
                if (*after)
                    after++;
                break;
            }
            p++;
            while (*p >= 0x20)
                p++;
        }
    }
    oldlen = after - pos;
    newlen = 0;
    while (r[newlen] >= 0x20)
        newlen++;
    newlen++;   // with its divider
    grow = newlen - oldlen;
    p = after;
    while (*p)
        p++;
    p++;        // past the NUL
    if (grow > 0 && b + len - p < grow)
        return -1;
    if (grow == 0 && memcmp(pos, r, newlen) == 0)
        return 0;
    if (grow > 0)
        memmove(after + grow, after, p - after);
    if (grow < 0)
        memmove(pos, pos - grow, p - (pos - grow));
    memcpy(pos, r, newlen);
    if (pos[newlen] == 0)
        pos[newlen - 1] = g_divider == '\n' ? '\n' : 0;   // the last field keeps a newline divider, any other is cut
    else
        pos[newlen - 1] = (unsigned char)g_divider;
    return newlen - 1;
}

// Sets the divider; returns the old one.
// 0x0040F120
extern "C" int func_0040F120(int divider)
{
    int old = g_divider;
    g_divider = (signed char)divider;
    return old;
}

// Rewrites buf in place with its field boundaries normalised. First part: bytes are copied; a run of control
// characters becomes one `divider`, and the first part ends after a run that is followed by '=' or ':' and then a
// control character. A divider written last becomes a newline (a NUL if that is the buffer's end and the divider is
// not a newline). Second part: a control character becomes a newline, and the control characters after it are skipped
// up to the next one equal to it.
// 0x0040F130
extern "C" void func_0040F130(char *buf, int divider)
{
    unsigned char *out = (unsigned char *)buf;
    unsigned char *in = (unsigned char *)buf;
    unsigned char *start = out;
    unsigned char d = (unsigned char)divider;
    unsigned char c;

    // first part [C 0x40F13C-0x40F1C0]: copy bytes; at a control character write the divider, skip the run of
    // control characters, and stop after it unless the next field starts ("X=" or "X:" with a printable value)
    while (*in) {
        c = *in;
        if (c >= 0x20) {
            *out++ = c;
            in++;
            continue;
        }
        *out++ = d;
        while ((unsigned char)(*in - 1) < 0x1F)
            in++;
        if (*in == '=' || *in == ':') {
            if (in[1] < 0x20)
                break;
        }
    }
    // a divider just written at the end becomes a newline (or NUL at the very end when the divider is not one)
    if (out != start && out[-1] == d) {
        out[-1] = (d == '\n' || *in) ? '\n' : 0;
    }
    // the rest [C 0x40F1F8-0x40F274]: printable bytes copied; a control character becomes a newline, then the bytes
    // after it are skipped while they are control characters different from it
    c = *in;
    while (c) {
        if (c >= 0x20) {
            *out++ = c;
            in++;
            c = *in;
            continue;
        }
        *out++ = '\n';
        unsigned char run = *in;
        in++;
        c = *in;
        while ((unsigned char)(c - 1) < 0x1F && c != run) {
            in++;
            c = *in;
        }
    }
    *out = 0;
}

// The value of field `tag` in buf (names compared through to_upper, the name preceded by the buffer's start or a byte
// <= 0x20; one space after the '=' or ':' skipped), or null. The search ends (null) at the first '=' or ':' that has
// no value after it (a byte < 0x20) and no name before it (a byte <= 0x20) [C 0x40F3D8].
// 0x0040F280
extern "C" char *TagFieldFind(char *buf, char *tag)
{
    unsigned char *b = (unsigned char *)buf;
    unsigned char *t0 = (unsigned char *)tag;
    unsigned char *last;
    unsigned char *p;

    if (!b || !*b || !t0 || !*t0)
        return 0;
    last = t0 + 1;
    while (*last)
        last++;
    last--;
    for (p = b;; p++) {
        unsigned char c = *p;
        if (!c)
            return 0;
        if (c != '=' && c != ':')
            continue;
        unsigned char next = p[1];
        if (next < 0x20 && p[-1] < 0x21)
            return 0;
        unsigned char *n = p - 1;
        if (n < b)
            continue;
        unsigned char *t = last;
        if (to_upper[*n] != to_upper[*t])
            continue;
        char *value = (char *)(next == ' ' ? p + 2 : p + 1);
        for (;;) {
            if (t == t0 && (n == b || n[-1] < 0x21))
                return value;
            n--;
            if (n < b)
                break;
            t--;
            if (t < t0)
                break;
            if (to_upper[*n] != to_upper[*t])
                break;
        }
    }
}

// TagFieldFind with the name prefix + tag (either may be null).
// 0x0040F400
extern "C" char *TagFieldFind2(char *buf, char *prefix, char *tag)
{
    char name[256];
    if (!prefix)
        return TagFieldFind(buf, tag);
    if (!tag)
        return TagFieldFind(buf, prefix);
    strcpy(name, prefix);
    strcat(name, tag);
    return TagFieldFind(buf, name);
}

// TagFieldFind with the name "%s%d" of tag and index (NAME0, NAME1, ...).
// 0x0040F478
extern "C" char *TagFieldFindIdx(char *buf, char *tag, int index)
{
    B3_RETAIL_FRAME(0x120);
    char *name = B3_FRAME_LOCAL(char, 0);   // retail's sp+0, 256 bytes [C 0x40F494]
    sprintf(name, D_004E23B0, tag, index);
    return TagFieldFind(buf, name);
}

// The text after the skip marker field "~~": its value with leading control and space bytes skipped, or null when
// there is no marker or nothing follows.
// 0x0040F4C0
extern "C" char *TagFieldSkip(char *buf)
{
    unsigned char *p = (unsigned char *)TagFieldFind(buf, D_004E23B8);
    if (!p)
        return 0;
    while ((unsigned char)(*p - 1) < 0x20)
        p++;
    if (!*p)
        return 0;
    return (char *)p;
}

// Removes field `tag`: from the start of its name to past its divider run (bytes 0x01-0x1F), the rest moved down.
// Returns 0, or -1 when there is no such field. The start is found from the value backwards to a byte <= 0x20, so with
// "NAME= value" (a space after the '=') only the value goes [C 0x40F548].
// 0x0040F520
extern "C" int TagFieldDelete(char *buf, char *tag)
{
    unsigned char *v = (unsigned char *)TagFieldFind(buf, tag);
    unsigned char *d;
    if (!v)
        return -1;
    d = v;
    while (d != (unsigned char *)buf && d[-1] >= 0x21)
        d--;
    while (*v >= 0x20)
        v++;
    while ((unsigned char)(*v - 1) < 0x1F)
        v++;
    while (*v)
        *d++ = *v++;
    *d = 0;
    return 0;
}

// Renames field `tag` to `name` (len: buf's size). Retail's two moves are broken [C]: a shorter name loops for ever
// (0x40F690: the copy loop advances neither pointer, and its source is the '=', never 0), and a longer one returns -1
// when the result would fit (0x40F6E8 tests the wrong way) and otherwise moves the tail without the '=' itself. Both
// are kept: the game never calls TagFieldRename. Returns 0, or -1 (no such field; see above).
// 0x0040F5F0
extern "C" int TagFieldRename(char *buf, int len, char *tag, char *name)
{
    unsigned char *b = (unsigned char *)buf;
    unsigned char *eq = (unsigned char *)TagFieldFind(buf, tag);
    unsigned char *start, *p;
    int grow;
    if (!eq)
        return -1;
    if (eq[-1] == ' ')
        eq--;
    eq--;   // the '=' or ':'
    start = eq;
    while (start != b && start[-1] >= 0x21)
        start--;
    grow = (int)strlen(name) - (int)(eq - start);
    if (grow < 0) {
        unsigned char *to = eq + grow;
        unsigned char c = *eq;
        if (c) {
            *to = c;
            while (*(volatile unsigned char *)eq)   // [C 0x40F690] never ends (see above)
                *to = *eq;
        }
        *eq = 0;
    }
    if (grow > 0) {
        p = eq;
        while (*p)
            p++;
        if (p - b < len - grow)
            return -1;   // [C 0x40F6EC] (see above)
        while (p != eq) {
            unsigned char c = *p;
            unsigned char *to = p + grow;
            p--;
            *to = c;
        }
    }
    while (*name)
        *start++ = *name++;
    return 0;
}

// Copies the NUL-terminated text src to out (len bytes, the copy NUL-terminated when len > 0); returns the number of
// bytes copied.
// 0x0040F768
extern "C" int TagFieldDupl(char *out, int len, char *src)
{
    int left = len;
    while (left >= 2 && *src) {
        *out++ = *src++;
        left--;
    }
    if (left > 0)
        *out = 0;
    return len - left;
}

// The name of buf's first field into out (outlen bytes, NUL-terminated): the bytes before its '=' or ':' back to a byte
// <= 0x20. Returns the name's length; 0 when there is none (as in TagFieldFind, the scan ends at an '=' or ':' with no
// value and no name).
// 0x0040F7B0
extern "C" int func_0040F7B0(char *buf, char *out, int outlen)
{
    unsigned char *b = (unsigned char *)buf;
    unsigned char *p, *s;
    int n = 0;
    if (outlen > 0)
        out[0] = 0;
    if (!b || !*b)
        return 0;
    for (p = b;; p++) {
        if (!*p)
            return 0;
        if (*p != '=' && *p != ':')
            continue;
        if (p[1] < 0x20 && p[-1] < 0x21)
            return 0;
        break;
    }
    s = p;
    if (p != b && p[-1] >= 0x21) {
        s--;
        while (s != b && s[-1] >= 0x21)
            s--;
    }
    if (s != p && outlen > 1) {
        while (s != p && n + 1 < outlen)
            out[n++] = *s++;
    }
    out[n] = 0;
    return n;
}

// Cuts buf at its first '=' or ':' that has no value after it (or at its end) and, if str is not null, puts "=\n"
// and str there (truncated to fit len). Returns 0, or -1 when fewer than 5 bytes are left.
// 0x0040F8B8
extern "C" int func_0040F8B8(char *buf, int len, char *str)
{
    unsigned char *p = (unsigned char *)buf;
    unsigned char *end;
    while (*p) {
        if ((*p == '=' || *p == ':') && p[1] < 0x20)
            break;
        p++;
    }
    *p = 0;
    if (!str)
        return 0;
    end = (unsigned char *)buf + len - 1;
    if (end - p < 5)
        return -1;
    *p++ = '=';
    *p++ = '\n';
    while (*str) {
        if (p == end)
            break;
        *p++ = *str++;
    }
    *p = 0;
    return 0;
}

// Appends the skip marker "~~=\n" (after a divider if buf does not end with one or a control byte). Returns 0, or -1
// when it does not fit len.
// 0x0040F978
extern "C" int func_0040F978(char *buf, int len)
{
    unsigned char *b = (unsigned char *)buf;
    char *m = D_004E23C0;
    int n = 0;
    while (b[n])
        n++;
    if (n > 0 && b[n - 1] >= 0x20 && b[n - 1] != g_divider && n < len - 1) {   // [C 0x40F9D4: lbu against lb]
        b[n] = (unsigned char)g_divider;
        n++;
        b[n] = 0;
    }
    if (!(n + 4 < len))
        return -1;
    while (*m)
        b[n++] = *m++;
    b[n] = 0;
    return 0;
}

// Sets field name to the decimal text of value ("-" for negatives; INT_MIN gives "-0" [C: negu keeps it negative]).
// 0x0040FA48
extern "C" int TagFieldSetNumber(char *buf, int len, char *name, int value)
{
    char rec[0x120];
    char *p = _TagFieldNametag(buf, rec, name);
    char *q;
    if (value < 0) {
        *p++ = '-';
        value = (int)(0u - (unsigned int)value);
    }
    q = p + 0x1F;
    *q = 0;
    while (value > 0) {
        *--q = (char)('0' + value % 10);
        value /= 10;
    }
    if (!*q)
        *--q = '0';
    do
        *p++ = *q++;
    while (*q);
    *p = 0;
    return _TagFieldInsert(buf, len, rec);
}

// Sets field name to the flag letters of flags: bit k gives flag_encode[k] ("@ABC..."), up to flag_encode's end.
// 0x0040FB30
extern "C" int TagFieldSetFlags(char *buf, int len, char *name, int flags)
{
    char rec[0x120];
    char *p = _TagFieldNametag(buf, rec, name);
    char *f = flag_encode;
    if (flags && *f) {
        for (;;) {
            if (flags & 1)
                *p++ = *f;
            flags >>= 1;   // [C sra: a negative mask runs to the table's end]
            if (!flags)
                break;
            f++;
            if (!*f)
                break;
        }
    }
    *p = 0;
    return _TagFieldInsert(buf, len, rec);
}

// Sets field name to the dotted quad of addr (high byte first).
// 0x0040FBD0
extern "C" int TagFieldSetAddress(char *buf, int len, char *name, unsigned int addr)
{
    char rec[0x120];
    unsigned char quad[4];
    char *p = _TagFieldNametag(buf, rec, name);
    int i;
    quad[3] = (unsigned char)addr;
    quad[2] = (unsigned char)(addr >> 8);
    quad[1] = (unsigned char)(addr >> 16);
    quad[0] = (unsigned char)(addr >> 24);
    for (i = 0; i < 4; i++) {
        unsigned int v = quad[i];
        if (i > 0)
            *p++ = '.';
        if (v >= 10) {
            if (v >= 100) {
                *p++ = (char)('0' + v / 100);
                v = v % 100;
            }
            *p++ = (char)('0' + v / 10);
            v = v % 10;
        }
        *p++ = (char)('0' + v);
    }
    *p = 0;
    return _TagFieldInsert(buf, len, rec);
}

// Sets field name to the characters of token (a four-character code, high byte first); a byte is written while the
// remaining word is above 0x20FFFFFF as a signed number, i.e. its top byte is 0x21-0x7F [C 0x40FD38].
// 0x0040FD00
extern "C" int TagFieldSetToken(char *buf, int len, char *name, int token)
{
    char rec[0x120];
    char *p = _TagFieldNametag(buf, rec, name);
    while (token) {
        if (token > 0x20FFFFFF)
            *p++ = (char)(token >> 24);
        token = (int)((unsigned int)token << 8);
    }
    *p = 0;
    return _TagFieldInsert(buf, len, rec);
}

// Sets field name to str, quoted ("...") when it holds a space; control bytes, 0x7F, '=', '"', ':', '%' and '^' are
// written as %XX (top_encode / btm_encode: hex digits). A null str deletes the field (and returns 0). Returns -1 when
// the text does not fit retail's 0x1200-byte record.
// 0x0040FD88
extern "C" int TagFieldSetString(char *buf, int len, char *name, char *str)
{
    char rec[0x1210];   // retail's is 0x1200 bytes (sp+0); a full one with its closing quote and NUL runs 1-2 past
    unsigned char *s = (unsigned char *)str;
    unsigned char *sp;
    char *p;
    int avail = 0x1200;
    if (!s) {
        TagFieldDelete(buf, name);
        return 0;
    }
    p = _TagFieldNametag(buf, rec, name);
    avail -= (int)(p - rec);
    sp = s;
    while (*sp && *sp != ' ')
        sp++;
    if (*sp == ' ') {
        *p++ = '"';
        avail--;
    }
    if (*s) {
        if (avail <= 0)
            return -1;
        for (;;) {
            unsigned char c = *s;
            if (c < 0x20 || c == 0x7F || c == '=' || c == '"' || c == ':' || c == '%' || c == '^') {
                if (avail >= 3) {
                    *p++ = '%';
                    *p++ = top_encode[*s];
                    *p++ = btm_encode[*s];
                }
                avail -= 3;
            } else {
                *p++ = (char)c;
                avail--;
            }
            s++;
            if (!*s || avail <= 0)
                break;
        }
    }
    if (avail <= 0)
        return -1;
    if (*sp == ' ')
        *p++ = '"';
    *p = 0;
    return _TagFieldInsert(buf, len, rec);
}

// Sets field name to "$" and the hex digits of n bytes of data. Returns -1 when they do not fit retail's 0x2100-byte
// record.
// 0x0040FF70
extern "C" int TagFieldSetBinary(char *buf, int len, char *name, unsigned char *data, int n)
{
    char rec[0x2100];
    char *p = _TagFieldNametag(buf, rec, name);
    *p++ = '$';
    if ((unsigned int)(0x2100 - (p - rec)) < (unsigned int)(n * 2 + 1))
        return -1;
    for (; n > 0; n--) {
        *p++ = top_encode[*data];
        *p++ = btm_encode[*data];
        data++;
    }
    *p = 0;
    return _TagFieldInsert(buf, len, rec);
}

// Sets field name to "^" and n bytes of data in the 7-bit form of _EncodeBinary7.
// 0x00410050
extern "C" int TagFieldSetBinary7(char *buf, int len, char *name, unsigned char *data, int n)
{
    char rec[0x2100];
    char *p = _TagFieldNametag(buf, rec, name);
    int avail, k;
    *p++ = '^';
    avail = 0x2100 - (int)(p - rec);
    if ((unsigned int)avail < (unsigned int)((n * 8 + 6) / 7 + 1))
        return -1;
    k = _EncodeBinary7(p, avail, data, n);
    if (k < 0)
        return -1;
    p += k;
    *p = 0;
    return _TagFieldInsert(buf, len, rec);
}

// Sets field name to a structure's fields, comma-separated, as the format fmt describes them (data: size bytes, or
// 64 KB when size < 0). Format items: "#text=" a comment (skipped); a count; 'a' skip count bytes (1 without one);
// 'b' / 'w' / 'l' a byte / halfword / word as hex (values above 0xFFFF0000 as "-" and their negation); 's' a string at
// the cursor (bytes with cmp_name < 2 as %XX), the cursor then moves by count; '*' after an item repeats it while data
// is left. Trailing commas are cut. [C] A zero number writes no digits but moves the record on by the item's width over
// what the record buffer held there (0x4102EC): retail's stack bytes, here whatever the host buffer held. Not called
// by the game.
// 0x00410128
extern "C" int TagFieldSetStructure(char *buf, int len, char *name, unsigned char *data, int size, char *fmt)
{
    char frame[1 + 0x1200];   // rec[-1] is read when nothing was written
    char *rec = frame + 1;
    unsigned char *cur = data;
    unsigned char *end = size < 0 ? data + 0x10000 : data + size;
    unsigned int value = 0;
    char *p;
    frame[0] = 0;
    p = _TagFieldNametag(buf, rec, name);
    if (*fmt && cur < end) {
        for (;;) {
            int count = 0;
            int width = 0;
            unsigned char *str = 0;
            char *next;
            if (*fmt == '#') {
                fmt++;
                for (;;) {
                    char c = *fmt;
                    if (!c)
                        break;
                    fmt++;
                    if (c == '=')
                        break;
                }
            }
            while ((unsigned char)(*fmt - '0') < 10) {
                count = (int)((unsigned int)count * 10u + (*fmt & 0xF));
                fmt++;
            }
            if (*fmt == 'a')
                cur += count ? count : 1;
            if (*fmt == 'b') {
                value = *cur;
                width = 2;
                cur += 1;
            }
            if (*fmt == 'w') {
                value = *(unsigned short *)cur;
                width = 4;
                cur += 2;
            }
            if (*fmt == 'l') {
                value = *(unsigned int *)cur;
                width = 8;
                cur += 4;
            }
            if (*fmt == 's') {
                str = cur;
                cur += count;
            }
            next = fmt + 1;
            if (width > 0) {
                char *q, *qend;
                if (value > 0xFFFF0000u) {
                    value = 0u - value;
                    *p++ = '-';
                }
                q = qend = p + width;
                *q = 0;
                while (value) {
                    *--q = btm_encode[value & 0xF];
                    value >>= 4;
                }
                if (p == q) {
                    p = qend;   // [C 0x4102EC] (see above)
                } else {
                    while (*q)
                        *p++ = *q++;
                    *p++ = ',';
                }
            }
            if (str) {
                while (*str) {
                    unsigned char c = *str++;
                    if (cmp_name[c] < 2) {
                        *p++ = '%';
                        *p++ = top_encode[c];
                        *p++ = btm_encode[c];
                    } else {
                        *p++ = (char)c;
                    }
                }
                *p++ = ',';
            }
            fmt = next;
            if (*fmt == '*')
                fmt--;
            if (!*fmt || !(cur < end))
                break;
        }
    }
    if (p[-1] == ',') {
        p--;
        while (p[-1] == ',')
            p--;
    }
    *p = 0;
    return _TagFieldInsert(buf, len, rec);
}

// Sets field name to "$" and str scrambled with key (the default key D_004E23C8 "GS" when null or empty): each byte
// is (str ^ previous output) rotated left by 3 in a byte (bits above 7 kept, as retail's or of the 32-bit shifts), xor
// the key's next byte, as two hex digits. [C] No bound on retail's 0x2100-byte record. Called once (the login).
// 0x00410448
extern "C" int TagFieldSetCrypt(char *buf, int len, char *name, char *key, char *str)
{
    char rec[0x2100];
    unsigned char *k;
    unsigned char *s = (unsigned char *)str;
    unsigned int prev = 0;
    char *p;
    if (!key || !*key)
        key = D_004E23C8;
    k = (unsigned char *)key;
    p = _TagFieldNametag(buf, rec, name);
    *p++ = '$';
    while (*s) {
        unsigned int v = *s ^ prev;
        unsigned int e = *k ^ ((v << 3) | (v >> 5));
        k++;
        if (!*k)
            k = (unsigned char *)key;
        prev = e & 0xFF;
        *p++ = top_encode[prev];
        *p++ = btm_encode[prev];
        s++;
    }
    *p = 0;
    return _TagFieldInsert(buf, len, rec);
}

// Sets field name to the date of secs (seconds since 1970, LobbyTime() when 0) as "Y.M.D h:mm:ss". Returns -1 when
// _SecsToTime fails (it never does).
// 0x00410558
extern "C" int TagFieldSetEpoch(char *buf, int len, char *name, unsigned int secs)
{
    B3_RETAIL_FRAME(0x1B0);
    DirtyTm *tm = B3_FRAME_LOCAL(DirtyTm, 0);    // [C sp+0]
    char *rec = B3_FRAME_LOCAL(char, 0x30);     // [C sp+0x30, 0x120 bytes]
    char *p;
    if (!secs)
        secs = LobbyTime();
    tm = _SecsToTime(tm, secs);
    if (!tm)
        return -1;
    p = _TagFieldNametag(buf, rec, name);
    sprintf(p, D_004D0540, tm->year + 1900, tm->mon + 1, tm->mday, tm->hour, tm->min, tm->sec);
    return _TagFieldInsert(buf, len, rec);
}

// Sets field name to the date year-month-day hour:min:sec less adjust seconds (0 when the date is not found).
// 0x00410630
extern "C" int TagFieldSetDate(char *buf, int len, char *name, int year, int month, int day, int hour, int min, int sec,
                               int adjust)
{
    DirtyTm tm;
    unsigned int secs;
    memset(&tm, 0, 0x24);
    tm.isdst = -1;
    tm.year = year - 1900;
    tm.mon = month - 1;
    tm.mday = day;
    tm.hour = hour;
    tm.min = min;
    tm.sec = sec;
    secs = _TimeToSecs(&tm);
    return TagFieldSetEpoch(buf, len, name, secs ? secs - adjust : 0);
}

// TagFieldSetDate with the date packed as year << 16 | month << 8 | day and the time as hour << 16 | min << 8 | sec.
// 0x00410718
extern "C" int TagFieldSetPackedDate(char *buf, int len, char *name, int date, int time, int adjust)
{
    DirtyTm tm;
    unsigned int secs;
    memset(&tm, 0, 0x24);
    tm.year = (int)((unsigned int)date >> 16) - 1900;
    tm.mon = ((date >> 8) & 0xFF) - 1;
    tm.mday = date & 0xFF;
    tm.hour = (time >> 16) & 0xFF;
    tm.min = (time >> 8) & 0xFF;
    tm.sec = time & 0xFF;
    tm.isdst = -1;
    secs = _TimeToSecs(&tm);
    return TagFieldSetEpoch(buf, len, name, secs ? secs - adjust : 0);
}

// Copies field name of src into buf (_TagFieldInsert); 0 when src has no such field.
// 0x00410800
extern "C" int func_00410800(char *buf, int len, char *name, char *src)
{
    unsigned char *v = (unsigned char *)TagFieldFind(src, name);
    if (!v)
        return 0;
    while (v != (unsigned char *)src && v[-1] >= 0x21)
        v--;
    return _TagFieldInsert(buf, len, (char *)v);
}

// Puts every field of src into buf (_TagFieldInsert each, scanning from a byte > 0x20 to the next control byte); the
// scan stops at src's end or at a field that starts with '=' or ':'. Returns how many inserts changed buf (> 0).
// 0x00410878
extern "C" int TagFieldSetMerge(char *buf, int len, char *src)
{
    unsigned char *p = (unsigned char *)src;
    int count = 0;
    for (;;) {
        unsigned char c = *p;
        if (!c)
            return count;
        if (c < 0x21) {
            p++;
            continue;
        }
        if (c == '=' || c == ':')
            return count;
        count += _TagFieldInsert(buf, len, (char *)p) > 0;
        while (*p >= 0x20)
            p++;
    }
}

// ---- reading values. A value pointer is what TagFieldFind returned; null means "no such field".

// The decimal value at str ('+' or '-' first allowed; 0 when no digit follows), or def when str is null.
// 0x00410D20
extern "C" int TagFieldGetNumber(char *str, int def)
{
    int sign = 1;
    int v = 0;
    if (!str)
        return def;
    if (*str == '+') {
        str++;
    } else if (*str == '-') {
        str++;
        sign = -1;
    }
    while ((unsigned char)(*str - '0') < 10) {
        v = (int)((unsigned int)v * 10u + (*str & 0xF));
        str++;
    }
    return (int)((unsigned int)sign * (unsigned int)v);
}

// The flags of the letters at str (flag_decode: letter -> bit, negative for anything else); 0 when str does not start
// with a flag letter, def when str is null.
// 0x00410DA0
extern "C" int TagFieldGetFlags(char *str, int def)
{
    int flags = 0;
    int bit;
    if (!str)
        return def;
    bit = flag_decode[(signed char)*str];
    if (bit < 0)
        return 0;
    do {
        flags |= 1 << (bit & 31);
        str++;
        bit = flag_decode[(signed char)*str];
    } while (bit >= 0);
    return flags;
}

// The dotted quad at str as a word (high byte first: each '.' shifts left by 8; a part's digits are added into the
// low byte's place without a bound [C 0x410E3C]), or def when str is null.
// 0x00410DF8
extern "C" unsigned int TagFieldGetAddress(char *str, unsigned int def)
{
    unsigned int v = 0;
    if (!str)
        return def;
    for (;; str++) {
        unsigned char c = (unsigned char)*str;
        if ((unsigned char)(c - '0') < 10)
            v = (v & 0xFFFFFF00u) | ((v & 0xFF) * 10 + (c & 0xF));
        else if (c == '.')
            v <<= 8;
        else
            return v;
    }
}

// The four-character code at str: up to four printable bytes (0x21-0x7E) shifted into 0x20202020 from the right
// (a short code keeps leading spaces); def when str is null or does not start with one.
// 0x00410E70
extern "C" int TagFieldGetToken(char *str, int def)
{
    unsigned int t = 0x20202020u;
    if (!str || *str < 0x21 || *str >= 0x7F)
        return def;
    for (;;) {
        t = (t << 8) | (unsigned int)(int)*str;
        if ((int)t > 0x20FFFFFE)
            return (int)t;
        str++;
        if (*str < 0x21 || *str >= 0x7F)
            return (int)t;
    }
}

// The value's text decoded: %XX (top_decode / btm_decode) is one byte, "%%" one '%', a '%' without two following
// bytes >= 0x20 is itself. The text ends at quote (when the value was quoted; else 0), a control byte, or delim
// (-1 for none). With out null: the decoded length (counted without the "%%" rule [C 0x4112A8]).
static int func_00410EF8_inl1(unsigned char *p, int quote, int delim)
{
    int n = 0;
    unsigned int c = *p;
    if (c == (unsigned int)quote || c < 0x20 || (int)c == delim)
        return 0;
    for (;;) {
        if (c == '%' && p[1] >= 0x20 && p[2] >= 0x20)
            p += 2;
        p++;
        c = *p;
        n++;
        if (c == (unsigned int)quote || c < 0x20 || (int)c == delim)
            return n;
    }
}

// The copy into out (outlen bytes with its NUL); returns the bytes written.
static int func_00410EF8_inl2(unsigned char *p, char *out, int outlen, int quote, int delim)
{
    int n = 1;
    unsigned int c;
    if (n < outlen) {
        c = *p;
        if (c != (unsigned int)quote && c >= 0x20 && (int)c != delim) {
            for (;;) {
                if (c != '%') {
                    *out++ = (char)*p++;
                    n++;
                } else if (p[1] == '%') {
                    *out++ = '%';
                    p += 2;
                    n++;
                } else if (p[1] < 0x20 || p[2] < 0x20) {
                    *out++ = (char)*p++;
                    n++;
                } else {
                    *out++ = (char)(top_decode[p[1]] | btm_decode[p[2]]);
                    p += 3;
                    n++;
                }
                if (!(n < outlen))
                    break;
                c = *p;
                if (c == (unsigned int)quote || c < 0x20 || (int)c == delim)
                    break;
            }
        }
    }
    *out = 0;
    return n - 1;
}

// The default text def into out (outlen bytes with its NUL), or its length when out is null; -1 when def is null.
static int func_00410EF8_inl3(char *out, int outlen, char *def)
{
    int n = 1;
    if (!def)
        return -1;
    if (!out)
        return (int)strlen(def);
    while (n < outlen && *def) {
        *out++ = *def++;
        n++;
    }
    *out = 0;
    return n - 1;
}

// Field index (0 first) of the value at str split at delim (a quoted value: within the quotes), decoded into out as
// TagFieldGetString does; def when str is null or has fewer parts. Returns the length, -1 when outlen <= 0 (or def is
// needed and null).
// 0x00410EF8
extern "C" int TagFieldGetDelim(char *str, char *out, int outlen, char *def, int index, int delim)
{
    unsigned char *p = (unsigned char *)str;
    int quote = 0;
    if (p) {
        if (*p == '"') {
            quote = '"';
            p++;
        }
        while (index > 0) {
            unsigned int c = *p;
            while (c != (unsigned int)quote && c >= 0x20 && (int)c != delim)
                c = *++p;
            if ((int)(signed char)*p != delim) {   // [C 0x410F60: lb against the delimiter word]
                p = 0;
                break;
            }
            p++;
            index--;
        }
    }
    if (!p)
        return func_00410EF8_inl3(out, outlen, def);
    if (!out)
        return func_00410EF8_inl1(p, quote, delim);
    if (outlen <= 0)
        return -1;
    return func_00410EF8_inl2(p, out, outlen, quote, delim);
}

// The value at str as text into out (outlen bytes with its NUL; quotes taken off, %XX decoded), or its length when out
// is null; def when str is null. A value starting with '^' is 7-bit binary (_DecodeBinary7; with out null its byte
// count, (n * 7) / 8 of the n bytes with bit 7 set). Returns the length, -1 when outlen <= 0 or def is needed and null.
// 0x00411170
extern "C" int TagFieldGetString(char *str, char *out, int outlen, char *def)
{
    unsigned char *p = (unsigned char *)str;
    int quote = 0;
    if (!p)
        return func_00410EF8_inl3(out, outlen, def);
    if (*p == '^') {
        if (!out) {
            unsigned char *q = p + 1;
            while ((signed char)*q < 0)
                q++;
            return (int)((q - p) - 1) * 7 / 8;
        }
        if (outlen <= 0)
            return -1;
        int n = _DecodeBinary7(out, outlen - 1, (char *)p + 1);
        out[n] = 0;
        return n;
    }
    if (*p == '"') {
        quote = '"';
        p++;
    }
    if (!out)
        return func_00410EF8_inl1(p, quote, -1);
    if (outlen <= 0)
        return -1;
    return func_00410EF8_inl2(p, out, outlen, quote, -1);
}

// The bytes of a binary value: "$" and hex pairs (pairs whose two digits are >= '0'), or "^" and the 7-bit form. Up
// to outlen bytes to out (no NUL); with out null their count. -1 when str is null, is neither, or outlen <= 0.
// 0x00411400
extern "C" int TagFieldGetBinary(char *str, char *out, int outlen)
{
    unsigned char *p = (unsigned char *)str;
    int n = 0;
    if (!p || (*p != '$' && *p != '^'))
        return -1;
    if (!out) {
        if (*p == '$') {
            p++;
            while (p[0] >= 0x30 && p[1] >= 0x30) {
                p += 2;
                n++;
            }
            return n;
        }
        unsigned char *q = p + 1;
        while ((signed char)*q < 0)
            q++;
        return (int)((q - p) - 1) * 7 / 8;
    }
    if (outlen <= 0)
        return -1;
    if (*p != '$')
        return _DecodeBinary7(out, outlen, (char *)p + 1);
    p++;
    while (p[0] >= 0x30 && p[1] >= 0x30) {
        n++;
        *out++ = (char)(top_decode[p[0]] | btm_decode[p[1]]);
        p += 2;
        if (!(n < outlen))
            break;
    }
    return n;
}

// The text of a value TagFieldSetCrypt wrote ("$" and hex pairs) unscrambled with key (default "GS"), into out
// (outlen bytes with its NUL), or the pair count when out is null. A value without the '$' is read as
// TagFieldGetString(str, out, outlen, def). -1 when str is null or outlen <= 0.
// 0x004118B8
extern "C" int TagFieldGetCrypt(char *str, char *out, int outlen, char *key, char *def)
{
    unsigned char *p = (unsigned char *)str;
    unsigned char *k;
    unsigned int prev = 0;
    int n;
    if (!p)
        return -1;
    if (*p != '$')
        return TagFieldGetString(str, out, outlen, def);
    if (!key || !*key)
        key = D_004E23C8;
    p++;
    if (!out) {
        n = 0;
        while (p[0] >= 0x30 && p[1] >= 0x30) {
            p += 2;
            n++;
        }
        return n;
    }
    if (outlen <= 0)
        return -1;
    n = 1;
    k = (unsigned char *)key;
    if (n < outlen && p[0] >= 0x30 && p[1] >= 0x30) {
        for (;;) {
            unsigned int e = top_decode[p[0]] | btm_decode[p[1]];
            unsigned int v;
            n++;
            v = *k ^ e;
            k++;
            if (!*k)
                k = (unsigned char *)key;
            *out++ = (char)(((v >> 3) | (v << 5)) ^ prev);
            prev = e;
            p += 2;
            if (!(n < outlen) || p[0] < 0x30 || p[1] < 0x30)
                break;
        }
    }
    *out = 0;
    return n - 1;
}

// The text after buf's "=<control byte>" part (what func_0040F8B8 writes) into out (outlen bytes with its NUL); returns
// a pointer to that text, or null (and def into out) when buf has none. The second argument is not read [C].
// 0x00410C28
extern "C" char *func_00410C28(char *buf, int unused, char *out, int outlen, char *def)
{
    char *p = buf;
    int n = 0;
    (void)unused;
    for (;;) {
        char c = *p;
        if (!c)
            break;
        if (c == '=' || c == ':') {
            signed char next = (signed char)p[1];
            if (next < 0x20) {
                if (!next)
                    break;
                p += 2;
                if (!out)
                    return p;
                outlen--;
                if (outlen > 0 && *p) {
                    char *s = p;
                    do
                        out[n++] = *s++;
                    while (n < outlen && *s);
                }
                out[n] = 0;
                return p;
            }
        }
        p++;
    }
    if (!out || !def)
        return 0;
    outlen--;
    if (outlen > 0) {
        while (*def) {
            out[n++] = *def++;
            if (!(n < outlen))
                break;
        }
    }
    out[n] = 0;
    return 0;
}

// Reads a structure from the comma-separated value str (null: an empty one) into out as fmt describes it (the format
// of TagFieldSetStructure): 'b' / 'w' / 'l' read up to 2 / 4 / 8 hex digits ('-' first negates; a comma after them is
// skipped only when the digits ran out before the width [C 0x41173C]), 's' copies up to count - 1 bytes (%XX decoded)
// and pads with zeros to count. size bounds out (64 KB - 1 when < 0). Returns the bytes written. With out null retail
// writes into its own frame and stops after the first item (its cursor, a stack address, is compared with size)
// [C 0x411600]; the same here, on the guest stack.
// 0x004115C0
extern "C" int TagFieldGetStructure(char *str, unsigned char *out, int size, char *fmt)
{
    B3_RETAIL_FRAME(0x440);
    unsigned char *scratch = B3_FRAME_LOCAL(unsigned char, 0);   // [C sp+0]
    unsigned char *p = (unsigned char *)str;
    unsigned int end = (out ? (unsigned int)out : 0u) + (size < 0 ? 0xFFFFu : (unsigned int)size);
    unsigned char *start, *cur;
    if (!p)
        p = (unsigned char *)D_004E23D0;
    if (!out)
        out = scratch;
    start = cur = out;
    if (*fmt) {
        for (;;) {
            int count = 0;
            int width = 0;
            if (*fmt == '#') {
                fmt++;
                for (;;) {
                    char c = *fmt;
                    if (!c)
                        break;
                    fmt++;
                    if (c == '=')
                        break;
                }
            }
            while ((unsigned char)(*fmt - '0') < 10) {
                count = (int)((unsigned int)count * 10u + (*fmt & 0xF));
                fmt++;
            }
            if (*fmt == 'a')
                cur += count ? count : 1;
            if (*fmt == 'b')
                width = 2;
            if (*fmt == 'w')
                width = 4;
            if (*fmt == 'l')
                width = 8;
            if (width > 0) {
                unsigned int v = 0;
                signed char sign = (signed char)*p;
                if (sign == '-')
                    p++;
                while ((signed char)*p >= 0x30) {
                    v = (v << 4) | btm_decode[(signed char)*p];
                    p++;
                    width--;
                    if (width <= 0)
                        break;
                }
                if (width > 0 && *p == ',')
                    p++;
                if (sign == '-')
                    v = 0u - v;
                if (*fmt == 'b') {
                    *cur = (unsigned char)v;
                    cur += 1;
                }
                if (*fmt == 'w') {
                    *(unsigned short *)cur = (unsigned short)v;
                    cur += 2;
                }
                if (*fmt == 'l') {
                    *(unsigned int *)cur = v;
                    cur += 4;
                }
            }
            if (*fmt == 's' && count > 0) {
                int i = 0;
                for (;;) {
                    signed char c = (signed char)*p;
                    if (!(c >= 0x30 || c == '%') || !(i + 1 < count))
                        break;
                    if (c != '%') {
                        cur[i] = *p++;
                    } else {
                        cur[i] = top_decode[(signed char)p[1]] | btm_decode[(signed char)p[2]];
                        p += 3;
                    }
                    i++;
                }
                while (i < count)
                    cur[i++] = 0;
                cur += i;
                if (*p == ',')
                    p++;
            }
            if (!((unsigned int)cur < end))
                break;
            fmt++;
            if (*fmt == '*')
                fmt--;
            if (!*fmt)
                break;
        }
    }
    return (int)(cur - start);
}

// The seconds since 1970 of a date value: "$" and hex digits, a plain number (digits then a byte <= 0x20), or
// "YYYY.MM.DD HH:MM:SS" (any one separator byte after each part; the year 1970-2107, the month 1-12, the day 1-31, the
// hour 0-23, minutes 0-59 and seconds 0-61 accepted, else 0). 0 (or a date _TimeToSecs does not find) gives def, and
// LobbyTime() when def is 0 too.
// 0x00411A50
extern "C" unsigned int TagFieldGetEpoch(char *str, unsigned int def)
{
    unsigned int v = 0;
    unsigned char *p = (unsigned char *)str;
    if (p) {
        if (*p == '$') {
            p++;
            while ((signed char)*p >= 0x30) {
                v = (v << 4) | btm_decode[(signed char)*p];
                p++;
            }
        } else if ((unsigned char)(*p - '0') < 10) {
            int n;
            unsigned char *q = (unsigned char *)_ParseNumber((char *)p, &n, 0);
            if ((signed char)*q < 0x21) {
                v = (unsigned int)n;
            } else {
                DirtyTm tm;
                memset(&tm, 0, 0x24);
                tm.isdst = -1;
                q = (unsigned char *)_ParseNumber((char *)p, &tm.year, 4);
                if ((unsigned char)(*q - '0') >= 10 && *q)
                    q++;
                q = (unsigned char *)_ParseNumber((char *)q, &tm.mon, 2);
                if ((unsigned char)(*q - '0') >= 10 && *q)
                    q++;
                q = (unsigned char *)_ParseNumber((char *)q, &tm.mday, 2);
                if ((unsigned char)(*q - '0') >= 10 && *q)
                    q++;
                q = (unsigned char *)_ParseNumber((char *)q, &tm.hour, 2);
                if ((unsigned char)(*q - '0') >= 10 && *q)
                    q++;
                q = (unsigned char *)_ParseNumber((char *)q, &tm.min, 2);
                if ((unsigned char)(*q - '0') >= 10 && *q)
                    q++;
                _ParseNumber((char *)q, &tm.sec, 2);
                if (!((unsigned int)(tm.year - 1970) < 138) || tm.mon <= 0 || tm.mon >= 13 || tm.mday <= 0 ||
                    tm.mday >= 32)
                    tm.year = 0;
                if (!((unsigned int)tm.hour < 24) || tm.min < 0 || tm.min >= 60 || tm.sec < 0 || tm.sec >= 62)
                    tm.year = 0;
                if (tm.year) {
                    tm.year -= 1900;
                    tm.mon -= 1;
                    v = _TimeToSecs(&tm);
                }
            }
        }
    }
    if (v)
        return v;
    if (def)
        return def;
    return LobbyTime();
}

// The date of a value (TagFieldGetEpoch) plus adjust seconds into the given ints (each may be null): year, month 1-12,
// day, hour, minute, second. Returns 0, or -1 when the value is no date (an epoch below 2).
// 0x00411D00
extern "C" int TagFieldGetDate(char *str, int *year, int *month, int *day, int *hour, int *min, int *sec, int adjust)
{
    DirtyTm t;
    DirtyTm *tm;
    unsigned int secs = TagFieldGetEpoch(str, 1);
    if (secs < 2)
        return -1;
    tm = _SecsToTime(&t, secs + adjust);
    if (!tm)
        return -1;
    if (year)
        *year = tm->year + 1900;
    if (month)
        *month = tm->mon + 1;
    if (day)
        *day = tm->mday;
    if (hour)
        *hour = tm->hour;
    if (min)
        *min = tm->min;
    if (sec)
        *sec = tm->sec;
    return 0;
}

// TagFieldGetDate packed: *date = year << 16 | month << 8 | day, *time = hour << 16 | min << 8 | sec.
// 0x00411E10
extern "C" int TagFieldGetPackedDate(char *str, int *date, int *time, int adjust)
{
    DirtyTm t;
    DirtyTm *tm;
    unsigned int secs = TagFieldGetEpoch(str, 1);
    if (secs < 2)
        return -1;
    tm = _SecsToTime(&t, secs + adjust);
    if (!tm)
        return -1;
    if (date)
        *date = (tm->year + 1900) << 16 | (tm->mon + 1) << 8 | tm->mday;
    if (time)
        *time = tm->hour << 16 | tm->min << 8 | tm->sec;
    return 0;
}

// Compares two values through to_upper, each ending at its closing quote (when quoted) or, unquoted, at a control
// byte: the difference of the first bytes that differ, 0 when equal; -1 when a is null or empty. The third argument is
// not read [C 0x411F24 jumps past its only use].
// 0x00411EE0
extern "C" int func_00411EE0(char *a, char *b, int unused)
{
    unsigned int qa = 0, qb = 0;
    unsigned int ca, cb;
    (void)unused;
    if (!a || !*a)
        return -1;
    if (*a == '"') {
        qa = '"';
        a++;
    }
    if (*b == '"') {
        qb = '"';
        b++;
    }
    do {
        ca = to_upper[(signed char)*a++];
        if (ca == qa || (ca < 0x20 && !qa))
            ca = 0;
        cb = to_upper[(signed char)*b++];
        if (cb == qb || (cb < 0x20 && !qb))
            cb = 0;
        if (ca != cb)
            break;
    } while (ca);
    return (int)(ca - cb);
}

// The name of buf's first field (the bytes before its first '=' back to a byte <= 0x20; buf[0] itself is not tested)
// into out (at most outlen bytes, then a NUL); returns a pointer to the value after the '=', or null when buf has no
// '='.
// 0x00411FA8
extern "C" char *func_00411FA8(char *buf, char *out, int outlen)
{
    unsigned char *p = (unsigned char *)buf;
    unsigned char *eq, *s;
    if (!p || !*p)
        return 0;
    while (*p != '=') {
        p++;
        if (!*p)
            return 0;
    }
    eq = s = p;
    if (s != (unsigned char *)buf) {
        s--;
        while (s != (unsigned char *)buf && *s >= 0x21)
            s--;
        if (s != (unsigned char *)buf)
            s++;
    }
    if (s < eq) {
        if (outlen <= 0) {
            *out = 0;
            return (char *)eq + 1;
        }
        do {
            *out++ = (char)*s++;
            outlen--;
        } while (s < eq && outlen > 0);
    }
    *out = 0;
    return (char *)eq + 1;
}
