"""Read and write Zero Hour .map files (the DataChunk "CkMp" format) from Python.

Map layout (top level chunks, in WorldBuilder's order):
  HeightMapData, BlendTileData, WorldInfo, SidesList (with PlayerScriptsList inside), ObjectsList,
  PolygonTriggers, GlobalLighting (WaypointsList is optional).

Every chunk is kept as a Chunk: name, version, body bytes and, for containers, children. The few chunks
the generator builds have helper writers below. A map read and written back unchanged is byte-identical
(see roundtrip()). Compressed retail maps ("EAR\\0" + RefPack) are decompressed on read; maps are written
uncompressed, which the engine accepts.
"""
import struct

DICT_BOOL, DICT_INT, DICT_REAL, DICT_ASCII, DICT_UNICODE = range(5)


def refpack_decode(src):
    if src[:4] == b'EAR\0':
        src = src[8:]
    typ = (src[0] << 8) | src[1]
    p = 2
    nsz = 4 if typ & 0x8000 else 3
    if typ & 0x0100:
        p += nsz
    size = int.from_bytes(src[p:p + nsz], 'big')
    p += nsz
    out = bytearray()
    while True:
        b0 = src[p]
        if not b0 & 0x80:
            b1 = src[p + 1]
            p += 2
            n = b0 & 3
            out += src[p:p + n]
            p += n
            off = ((b0 & 0x60) << 3) + b1 + 1
            cnt = ((b0 & 0x1c) >> 2) + 3
        elif not b0 & 0x40:
            b1, b2 = src[p + 1], src[p + 2]
            p += 3
            n = b1 >> 6
            out += src[p:p + n]
            p += n
            off = ((b1 & 0x3f) << 8) + b2 + 1
            cnt = (b0 & 0x3f) + 4
        elif not b0 & 0x20:
            b1, b2, b3 = src[p + 1], src[p + 2], src[p + 3]
            p += 4
            n = b0 & 3
            out += src[p:p + n]
            p += n
            off = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1
            cnt = ((b0 & 0x0c) << 6) + b3 + 5
        else:
            p += 1
            n = ((b0 & 0x1f) << 2) + 4
            if n <= 112:
                out += src[p:p + n]
                p += n
                continue
            n = b0 & 3
            out += src[p:p + n]
            p += n
            break
        start = len(out) - off
        if off >= cnt:
            out += out[start:start + cnt]
        else:
            for i in range(cnt):
                out.append(out[start + i])
    assert len(out) == size, (len(out), size)
    return bytes(out)


class Reader:
    def __init__(self, data, pos=0, names=None):
        self.d, self.p, self.names = data, pos, names

    def take(self, n):
        b = self.d[self.p:self.p + n]
        self.p += n
        return b

    def i32(self):
        return struct.unpack('<i', self.take(4))[0]

    def u32(self):
        return struct.unpack('<I', self.take(4))[0]

    def u16(self):
        return struct.unpack('<H', self.take(2))[0]

    def f32(self):
        return struct.unpack('<f', self.take(4))[0]

    def byte(self):
        return self.take(1)[0]

    def astr(self):
        return self.take(self.u16()).decode('latin1')

    def ustr(self):
        return self.take(self.u16() * 2).decode('utf-16-le')

    def dict(self):
        """Ordered list of (key, type, value)."""
        out = []
        for _ in range(self.u16()):
            kt = self.u32()
            t, key = kt & 0xff, self.names[kt >> 8]
            if t == DICT_BOOL:
                v = bool(self.byte())
            elif t == DICT_INT:
                v = self.i32()
            elif t == DICT_REAL:
                v = self.f32()
            elif t == DICT_ASCII:
                v = self.astr()
            elif t == DICT_UNICODE:
                v = self.ustr()
            else:
                raise ValueError('dict type %d' % t)
            out.append((key, t, v))
        return out


# Chunks whose body is only child chunks.
CONTAINERS = {'ObjectsList'}


class Chunk:
    def __init__(self, name, version, body=b'', children=None):
        self.name, self.version, self.body = name, version, body
        self.children = children


class Writer:
    """Collects bytes; names used in chunks and dict keys go into the file's name table."""

    def __init__(self, names):
        self.names = names  # name -> id (shared with the file)
        self.b = bytearray()

    def nid(self, name):
        if name not in self.names:
            self.names[name] = len(self.names) + 1
        return self.names[name]

    def i32(self, v):
        self.b += struct.pack('<i', v)
        return self

    def u32(self, v):
        self.b += struct.pack('<I', v)
        return self

    def f32(self, v):
        self.b += struct.pack('<f', v)
        return self

    def byte(self, v):
        self.b += bytes([v & 0xff])
        return self

    def raw(self, data):
        self.b += data
        return self

    def astr(self, s):
        e = s.encode('latin1')
        self.b += struct.pack('<H', len(e)) + e
        return self

    def ustr(self, s):
        e = s.encode('utf-16-le')
        self.b += struct.pack('<H', len(e) // 2) + e
        return self

    def dict(self, items):
        """items: list of (key, type, value)."""
        self.b += struct.pack('<H', len(items))
        for key, t, v in items:
            self.u32(self.nid(key) << 8 | t)
            if t == DICT_BOOL:
                self.byte(1 if v else 0)
            elif t == DICT_INT:
                self.i32(v)
            elif t == DICT_REAL:
                self.f32(v)
            elif t == DICT_ASCII:
                self.astr(v)
            elif t == DICT_UNICODE:
                self.ustr(v)
        return self

    def chunk(self, name, version, body):
        self.b += struct.pack('<IHi', self.nid(name), version, len(body)) + body
        return self


class MapFile:
    def __init__(self, data=None):
        self.names = {}   # name -> id
        self.chunks = []
        if data is not None:
            self._read(data)

    @staticmethod
    def load(path):
        with open(path, 'rb') as f:
            data = f.read()
        if data[:4] == b'EAR\0':
            data = refpack_decode(data)
        return MapFile(data)

    def _read(self, data):
        rd = Reader(data)
        assert rd.take(4) == b'CkMp'
        n = rd.i32()
        for _ in range(n):
            name = rd.take(rd.byte()).decode('latin1')
            self.names[name] = rd.u32()
        self.id_names = {v: k for k, v in self.names.items()}
        self.chunks = self._read_chunks(data, rd.p, len(data))

    def _read_chunks(self, data, p, end):
        out = []
        while p < end:
            cid, ver, size = struct.unpack_from('<IHi', data, p)
            p += 10
            name = self.id_names[cid]
            body = data[p:p + size]
            c = Chunk(name, ver, body)
            if name in CONTAINERS:
                c.children = self._read_chunks(data, p, p + size)
            elif name == 'SidesList':
                # header fields then PlayerScriptsList chunk(s): find where the sub chunks start
                c.children = None
            p += size
            out.append(c)
        return out

    def reader(self, body):
        return Reader(body, 0, self.id_names)

    def find(self, name):
        for c in self.chunks:
            if c.name == name:
                return c
        return None

    def _write_chunk(self, w, c):
        if c.children is not None and c.name in CONTAINERS:
            inner = Writer(w.names)
            for ch in c.children:
                self._write_chunk(inner, ch)
            body = bytes(inner.b)
        else:
            body = c.body
        w.chunk(c.name, c.version, body)

    def write(self):
        w = Writer(self.names)
        for c in self.chunks:
            self._write_chunk(w, c)
        head = bytearray(b'CkMp')
        items = list(self.names.items())
        head += struct.pack('<i', len(items))
        for name, cid in items:
            e = name.encode('latin1')
            head += bytes([len(e)]) + e + struct.pack('<I', cid)
        return bytes(head) + bytes(w.b)


def roundtrip(path):
    m = MapFile.load(path)
    data = open(path, 'rb').read()
    if data[:4] == b'EAR\0':
        data = refpack_decode(data)
    return m.write() == data
