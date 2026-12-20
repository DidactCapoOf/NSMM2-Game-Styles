"""Read / write the one texture of a WU_Field_* model file (.zs: zstd > SARC > output.bfres > BNTX)."""
import struct, sys, zstandard
sys.path.insert(0, '/home/claude/tools')
import bntx_add
from sarc import sarc, sarc_rebuild


def load(path):
    raw = zstandard.ZstdDecompressor().decompress(open(path, 'rb').read(), max_output_size=1 << 28)
    files = sarc(raw)
    fres = files['output.bfres']
    bo = fres.find(b'BNTX'); bs = struct.unpack_from('<I', fres, bo + 0x1c)[0]
    img, inf = bntx_add.read_rgba8(bytes(fres[bo:bo + bs]), 0)
    return dict(raw=raw, files=files, bo=bo, bs=bs), img, inf


def save(ctx, inf, img, out):
    files = dict(ctx['files'])
    fres = bytearray(files['output.bfres'])
    bntx = bytearray(fres[ctx['bo']:ctx['bo'] + ctx['bs']])
    sw, bhl = bntx_add.swizzle_rgba8(img.convert('RGBA'))
    assert bhl == inf['bhl'] and len(sw) <= struct.unpack_from('<I', bntx, inf['info'] + 0x50)[0]
    bntx[inf['mip']:inf['mip'] + len(sw)] = sw
    chk, _ = bntx_add.read_rgba8(bytes(bntx), 0)
    assert chk.tobytes() == img.convert('RGBA').tobytes()
    fres[ctx['bo']:ctx['bo'] + ctx['bs']] = bntx
    files['output.bfres'] = bytes(fres)
    raw = sarc_rebuild(ctx['raw'], files)
    open(out, 'wb').write(zstandard.ZstdCompressor(level=19).compress(raw))


def load_bytes(zs):
    raw = zstandard.ZstdDecompressor().decompress(zs, max_output_size=1 << 28)
    files = sarc(raw)
    fres = files['output.bfres']
    bo = fres.find(b'BNTX'); bs = struct.unpack_from('<I', fres, bo + 0x1c)[0]
    b = bytes(fres[bo:bo + bs])
    n = len(bntx_add.read_texture_names(b))
    texs = [bntx_add.read_rgba8(b, i) for i in range(n)]
    return dict(raw=raw, files=files, bo=bo, bs=bs), texs


def save_multi(ctx, texs, new):
    """new: {index: PIL image of the same size}; returns the .zs bytes."""
    files = dict(ctx['files'])
    fres = bytearray(files['output.bfres'])
    bntx = bytearray(fres[ctx['bo']:ctx['bo'] + ctx['bs']])
    for i, img in new.items():
        inf = texs[i][1]
        sw, bhl = bntx_add.swizzle_rgba8(img.convert('RGBA'))
        assert bhl == inf['bhl'] and img.size == (inf['w'], inf['h']), (bhl, inf)
        bntx[inf['mip']:inf['mip'] + len(sw)] = sw
        chk, _ = bntx_add.read_rgba8(bytes(bntx), i)
        assert chk.tobytes() == img.convert('RGBA').tobytes()
    fres[ctx['bo']:ctx['bo'] + ctx['bs']] = bntx
    files['output.bfres'] = bytes(fres)
    return zstandard.ZstdCompressor(level=19).compress(sarc_rebuild(ctx['raw'], files))
