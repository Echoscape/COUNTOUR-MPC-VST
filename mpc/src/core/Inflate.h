// Small zlib/DEFLATE decoder (RFC 1950/1951) for reading ShaperBox state blobs on the MPC.
// Written for Contour by ECHOSCAPE. Fixed + dynamic Huffman, stored blocks; no external dependencies.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

namespace ct {

class Inflater
{
public:
    // Decompresses a zlib stream (2-byte header) or raw deflate. Returns false on corrupt data.
    static bool zlib (const uint8_t* src, size_t len, std::vector<uint8_t>& out, size_t maxOut = 64u << 20)
    {
        if (len < 2) return false;
        size_t start = 0;
        if ((src[0] & 0x0F) == 8 && ((src[0] << 8) | src[1]) % 31 == 0) start = 2;
        Inflater z (src + start, len - start, out, maxOut);
        return z.run();
    }

private:
    struct Huff { uint16_t counts[16]; uint16_t symbols[320]; };

    Inflater (const uint8_t* s, size_t n, std::vector<uint8_t>& o, size_t maxOut) : src (s), end (s + n), out (o), limit (maxOut) {}

    const uint8_t* src; const uint8_t* end;
    std::vector<uint8_t>& out;
    size_t limit;
    uint32_t bitBuf = 0; int bitCnt = 0; bool bad = false;

    int bits (int n)
    {
        while (bitCnt < n)
        {
            if (src >= end) { bad = true; return 0; }
            bitBuf |= (uint32_t) (*src++) << bitCnt;
            bitCnt += 8;
        }
        const int v = (int) (bitBuf & ((1u << n) - 1));
        bitBuf >>= n; bitCnt -= n;
        return v;
    }

    static void build (Huff& h, const uint8_t* lengths, int n)
    {
        std::memset (h.counts, 0, sizeof h.counts);
        for (int i = 0; i < n; ++i) h.counts[lengths[i]]++;
        h.counts[0] = 0;
        uint16_t offs[16]; offs[1] = 0;
        for (int i = 1; i < 15; ++i) offs[i + 1] = (uint16_t) (offs[i] + h.counts[i]);
        for (int i = 0; i < n; ++i) if (lengths[i]) h.symbols[offs[lengths[i]]++] = (uint16_t) i;
    }

    int decode (const Huff& h)
    {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len)
        {
            code |= bits (1);
            if (bad) return -1;
            const int count = h.counts[len];
            if (code - count < first) return h.symbols[index + (code - first)];
            index += count; first += count; first <<= 1; code <<= 1;
        }
        bad = true;
        return -1;
    }

    bool codes (const Huff& lit, const Huff& dist)
    {
        static const uint16_t lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
        static const uint8_t lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
        static const uint16_t dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
        static const uint8_t dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
        for (;;)
        {
            int sym = decode (lit);
            if (bad || sym < 0) return false;
            if (sym < 256) { if (out.size() >= limit) return false; out.push_back ((uint8_t) sym); continue; }
            if (sym == 256) return true;
            sym -= 257;
            if (sym >= 29) return false;
            const int len = lbase[sym] + bits (lext[sym]);
            const int ds = decode (dist);
            if (bad || ds < 0 || ds >= 30) return false;
            const size_t d = (size_t) (dbase[ds] + bits (dext[ds]));
            if (bad || d > out.size() || out.size() + (size_t) len > limit) return false;
            const size_t from = out.size() - d;
            for (int i = 0; i < len; ++i) out.push_back (out[from + (size_t) i]);
        }
    }

    bool run()
    {
        int last = 0;
        do
        {
            last = bits (1);
            const int type = bits (2);
            if (bad) return false;
            if (type == 0)
            {
                bitBuf = 0; bitCnt = 0;
                if (end - src < 4) return false;
                const unsigned n = src[0] | (src[1] << 8);
                src += 4;
                if ((size_t) (end - src) < n || out.size() + n > limit) return false;
                out.insert (out.end(), src, src + n);
                src += n;
            }
            else if (type == 1)
            {
                static thread_local Huff lit, dist; static thread_local bool made = false;
                if (! made)
                {
                    uint8_t l[288];
                    for (int i = 0; i < 144; ++i) l[i] = 8;
                    for (int i = 144; i < 256; ++i) l[i] = 9;
                    for (int i = 256; i < 280; ++i) l[i] = 7;
                    for (int i = 280; i < 288; ++i) l[i] = 8;
                    build (lit, l, 288);
                    uint8_t d[30]; std::memset (d, 5, sizeof d);
                    build (dist, d, 30);
                    made = true;
                }
                if (! codes (lit, dist)) return false;
            }
            else if (type == 2)
            {
                const int hlit = bits (5) + 257, hdist = bits (5) + 1, hclen = bits (4) + 4;
                static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
                uint8_t lens[320]; std::memset (lens, 0, sizeof lens);
                for (int i = 0; i < hclen; ++i) lens[order[i]] = (uint8_t) bits (3);
                Huff lc; build (lc, lens, 19);
                int idx = 0;
                std::memset (lens, 0, sizeof lens);
                while (idx < hlit + hdist)
                {
                    const int sym = decode (lc);
                    if (bad || sym < 0) return false;
                    if (sym < 16) { lens[idx++] = (uint8_t) sym; continue; }
                    int rep = 0, val = 0;
                    if (sym == 16) { if (idx == 0) return false; val = lens[idx - 1]; rep = 3 + bits (2); }
                    else if (sym == 17) rep = 3 + bits (3);
                    else rep = 11 + bits (7);
                    if (idx + rep > hlit + hdist) return false;
                    while (rep--) lens[idx++] = (uint8_t) val;
                }
                Huff lit, dist;
                build (lit, lens, hlit);
                build (dist, lens + hlit, hdist);
                if (! codes (lit, dist)) return false;
            }
            else return false;
        } while (! last);
        return true;
    }
};

} // namespace ct
