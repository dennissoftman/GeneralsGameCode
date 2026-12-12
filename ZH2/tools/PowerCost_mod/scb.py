"""Read and write SAGE script files (.scb, the DataChunk "CkMp" format) for ZH 2.0 data builds.

Only the script tree is parsed: PlayerScriptsList > ScriptList > ScriptGroup > Script > OrCondition >
Condition, and ScriptAction / ScriptActionFalse. Every other chunk is kept as raw bytes, so a file that is
read and written back unchanged is byte-identical (checked by roundtrip()).
"""
import struct

CONTAINERS = {'PlayerScriptsList', 'ScriptList', 'ScriptGroup', 'Script', 'OrCondition'}
LEAVES = {'Condition', 'ScriptAction', 'ScriptActionFalse'}
COORD3D = 16  # Parameter::COORD3D


class Reader:
    def __init__(self, data, pos=0):
        self.d, self.p = data, pos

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


def w_astr(s):
    b = s.encode('latin1')
    return struct.pack('<H', len(b)) + b


class Param:
    def __init__(self, ptype, i=0, r=0.0, s='', coord=None):
        self.type, self.i, self.r, self.s, self.coord = ptype, i, r, s, coord

    @staticmethod
    def read(rd):
        t = rd.i32()
        if t == COORD3D:
            return Param(t, coord=(rd.f32(), rd.f32(), rd.f32()))
        return Param(t, rd.i32(), rd.f32(), rd.astr())

    def write(self):
        if self.type == COORD3D:
            return struct.pack('<i3f', self.type, *self.coord)
        return struct.pack('<iif', self.type, self.i, self.r) + w_astr(self.s)


class Chunk:
    """name, version, header fields (containers) or type/key/params (leaves), children."""

    def __init__(self, name, version):
        self.name, self.version = name, version
        self.fields, self.children, self.raw = [], [], None
        self.type = self.key = None
        self.keytype = 0
        self.params = []

    def copy(self):
        c = Chunk(self.name, self.version)
        c.fields = list(self.fields)
        c.raw, c.type, c.key, c.keytype = self.raw, self.type, self.key, self.keytype
        c.params = [Param(p.type, p.i, p.r, p.s, p.coord) for p in self.params]
        c.children = [ch.copy() for ch in self.children]
        return c

    # Script header fields
    @property
    def script_name(self):
        return self.fields[0]

    def walk(self):
        yield self
        for c in self.children:
            yield from c.walk()


class ScbFile:
    def __init__(self, data):
        rd = Reader(data)
        assert rd.take(4) == b'CkMp'
        n = rd.i32()
        self.toc = {}
        self.toc_order = []
        for _ in range(n):
            name = rd.take(rd.byte()).decode('latin1')
            cid = rd.u32()
            self.toc[cid] = name
            self.toc_order.append((name, cid))
        self.ids = {name: cid for name, cid in self.toc_order}
        self.chunks = self._read_chunks(rd, len(data))

    def name_id(self, name):
        """TOC id for a name, adding it when it's new."""
        if name not in self.ids:
            cid = max(self.ids.values()) + 1
            self.ids[name] = cid
            self.toc[cid] = name
            self.toc_order.append((name, cid))
        return self.ids[name]

    def _read_chunks(self, rd, end):
        out = []
        while rd.p < end:
            cid, ver, size = rd.u32(), rd.u16(), rd.i32()
            name = self.toc[cid]
            stop = rd.p + size
            c = Chunk(name, ver)
            if name == 'ScriptGroup':
                c.fields = [rd.astr(), rd.byte()] + ([rd.byte()] if ver >= 2 else [])
                c.children = self._read_chunks(rd, stop)
            elif name == 'Script':
                c.fields = [rd.astr() for _ in range(4)] + [rd.byte() for _ in range(6)]
                if ver >= 2:
                    c.fields.append(rd.i32())
                c.children = self._read_chunks(rd, stop)
            elif name in CONTAINERS:
                c.children = self._read_chunks(rd, stop)
            elif name in LEAVES:
                c.type = rd.i32()
                if (name == 'Condition' and ver >= 4) or (name != 'Condition' and ver >= 2):
                    kt = rd.u32()  # name key: TOC id << 8 | Dict type
                    c.key, c.keytype = self.toc[kt >> 8], kt & 0xff
                c.params = [Param.read(rd) for _ in range(rd.i32())]
            else:
                c.raw = rd.take(size)
            assert rd.p == stop, (name, rd.p, stop)
            out.append(c)
        return out

    def _write_chunk(self, c):
        if c.raw is not None:
            body = c.raw
        elif c.name == 'ScriptGroup':
            body = w_astr(c.fields[0]) + bytes(c.fields[1:]) + b''.join(self._write_chunk(x) for x in c.children)
        elif c.name == 'Script':
            body = b''.join(w_astr(s) for s in c.fields[:4]) + bytes(c.fields[4:10])
            if c.version >= 2:
                body += struct.pack('<i', c.fields[10])
            body += b''.join(self._write_chunk(x) for x in c.children)
        elif c.name in CONTAINERS:
            body = b''.join(self._write_chunk(x) for x in c.children)
        else:
            body = struct.pack('<i', c.type)
            if c.key is not None:
                body += struct.pack('<I', self.name_id(c.key) << 8 | c.keytype)
            body += struct.pack('<i', len(c.params)) + b''.join(p.write() for p in c.params)
        return struct.pack('<IHi', self.name_id(c.name), c.version, len(body)) + body

    def write(self):
        chunks = b''.join(self._write_chunk(c) for c in self.chunks)  # may add TOC names
        head = b'CkMp' + struct.pack('<i', len(self.toc_order))
        for name, cid in self.toc_order:
            b = name.encode('latin1')
            head += bytes([len(b)]) + b + struct.pack('<I', cid)
        return head + chunks


def roundtrip(data):
    return ScbFile(data).write() == data
