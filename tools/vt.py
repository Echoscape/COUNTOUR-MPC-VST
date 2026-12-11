"""JUCE ValueTree binary reader (ShaperBox 3 state)."""
import struct, zlib

def cint(d, p):
    n = d[p]; p += 1
    neg = n & 0x80; n &= 0x7f
    v = int.from_bytes(d[p:p + n], 'little'); p += n
    return (-v if neg else v), p

def cstr(d, p):
    e = d.index(0, p); return d[p:e].decode('utf-8', 'replace'), e + 1

def var(d, p):
    size, p = cint(d, p)
    if size == 0: return None, p
    t = d[p]; body = d[p + 1:p + size]; p += size
    if t == 1: return struct.unpack('<i', body[:4])[0], p
    if t == 2: return True, p
    if t == 3: return False, p
    if t == 4: return struct.unpack('<d', body[:8])[0], p
    if t == 5: return body[:-1].decode('utf-8', 'replace') if body.endswith(b'\0') else body.decode('utf-8', 'replace'), p
    if t == 6: return struct.unpack('<q', body[:8])[0], p
    if t == 8: return bytes(body), p
    if t == 7:
        n, q = cint(body, 0); arr = []
        for _ in range(n):
            v, q = var(body, q); arr.append(v)
        return arr, p
    return ('?', t, bytes(body)), p

class Node:
    __slots__ = ('type', 'props', 'kids')
    def __init__(s, t): s.type = t; s.props = {}; s.kids = []
    def get(s, k, default=None): return s.props.get(k, default)
    def find(s, typ=None, id=None):
        for c in s.kids:
            if (typ is None or c.type == typ) and (id is None or c.props.get('id') == id): return c
        return None
    def walk(s):
        yield s
        for c in s.kids: yield from c.walk()

def tree(d, p=0):
    t, p = cstr(d, p)
    n = Node(t)
    np_, p = cint(d, p)
    for _ in range(np_):
        k, p = cstr(d, p)
        v, p = var(d, p)
        n.props[k] = v
    nk, p = cint(d, p)
    for _ in range(nk):
        c, p = tree(d, p); n.kids.append(c)
    return n, p

def load(path):
    d = open(path, 'rb').read()
    i = d.find(b'#zip#\x00')
    if i < 0:
        return None
    raw = zlib.decompressobj().decompress(d[i + 6:])
    return tree(raw)[0]

def dump(n, depth=0, maxd=99, out=None):
    out = out if out is not None else []
    pr = ' '.join('%s=%r' % (k, v if not isinstance(v, float) else round(v, 4)) for k, v in n.props.items())
    out.append('  ' * depth + n.type + ' ' + pr)
    if depth < maxd:
        for c in n.kids: dump(c, depth + 1, maxd, out)
    return out
