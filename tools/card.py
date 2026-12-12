"""Read-only catalogue for the supplied CTR-P-ABRE card. Python 3.10+."""
import hashlib
import struct
from dataclasses import dataclass
from pathlib import Path

SHA256 = "8c5770c06d3745f5edec3b01ecd8395ad7d14866a6242b0ce4422334c879ffdf"


@dataclass(frozen=True)
class Asset:
    name: str
    offset: int
    size: int

    @property
    def ext(self):
        return Path(self.name).suffix.lower()

    def part(self, name, pos, size):
        if pos < 0 or size < 0 or pos + size > self.size:
            raise ValueError(f"{name} exceeds {self.name}")
        return Asset(name, self.offset + pos, size)

    def read(self, fp, size=None):
        count = self.size if size is None else size
        if not 0 <= count <= self.size:
            raise ValueError(f"invalid length in {self.name}")
        fp.seek(self.offset)
        data = fp.read(count)
        if len(data) != count:
            raise ValueError(f"short read at {self.offset:#x}")
        return data


def check_image(fp):
    fp.seek(0)
    digest = hashlib.sha256()
    for chunk in iter(lambda: fp.read(4 << 20), b""):
        digest.update(chunk)
    if digest.hexdigest() != SHA256:
        raise ValueError("expected the exact US Rev.00 input listed in README.md")


def files(fp):
    card = Asset("NCSD", 0, fp.seek(0, 2))
    header = card.read(fp, 512)
    pos, size = struct.unpack_from("<II", header, 0x120)
    app = card.part("NCCH", pos * 512, size * 512)
    h = app.read(fp, 512)
    if (header[256:260], h[256:260], h[336:346]) != (b"NCSD", b"NCCH", b"CTR-P-ABRE"):
        raise ValueError("expected CTR-P-ABRE")
    pos, size = struct.unpack_from("<II", h, 0x1b0)
    rom = app.part("RomFS", pos * 512, size * 512)
    ivfc = rom.read(fp, 0x60)
    if ivfc[:4] != b"IVFC":
        raise ValueError("expected a readable IVFC filesystem")
    block_exp = struct.unpack_from("<I", ivfc, 0x4c)[0]
    if block_exp != 12 or struct.unpack_from("<I", ivfc, 8)[0] > 4096 - 0x60:
        raise ValueError("unsupported IVFC layout")
    level = rom.part("level 3", 4096, struct.unpack_from("<Q", ivfc, 0x44)[0])
    _, _, _, do, ds, _, _, fo, fs, data = struct.unpack("<10I", level.read(fp, 40))
    dirs = level.part("directories", do, ds).read(fp)
    table = level.part("files", fo, fs).read(fp)

    def path(parent):
        names = []
        visited = set()
        while parent:
            if parent in visited:
                raise ValueError("directory cycle")
            visited.add(parent)
            ancestor, length = struct.unpack_from("<I16xI", dirs, parent)
            names.append(dirs[parent+24:parent+24+length].decode("utf-16-le"))
            parent = ancestor
        return "/".join(reversed(names))

    p = 0
    while p < fs:
        parent, pos, size, length = struct.unpack_from("<I4xQQ4xI", table, p)
        name = table[p+32:p+32+length].decode("utf-16-le")
        yield level.part(f"{path(parent)}/{name}".lstrip("/"), data+pos, size)
        p += 32 + ((length + 3) & ~3)
    if p != fs:
        raise ValueError("misaligned RomFS table")


def members(archive, fp):
    """Yield logical asset, type ID, unpacked bytes. ARC v16 in this revision."""
    import zlib
    magic, version, count, raw = struct.unpack("<4sHHI", archive.read(fp, 12))
    if (magic, version) != (b"ARC\0", 16) or raw not in (0, 1):
        raise ValueError(f"unsupported ARC in {archive.name}")
    table = archive.read(fp, 12 + count * 80)
    for i in range(count):
        name, kind, size, flags, offset = struct.unpack_from("<64s4I", table, 12 + 80*i)
        name = name.split(b"\0")[0].decode("ascii").replace("\\", "/")
        if flags >> 29 != 2 or offset < len(table):
            raise ValueError(f"unexpected ARC record {i} in {archive.name}")
        entry = archive.part(name, offset, size)
        data = entry.read(fp)
        if not raw:
            data = zlib.decompress(data)
        if len(data) != flags & 0x1fffffff:
            raise ValueError(f"size mismatch for {name}")
        yield entry, kind, data
