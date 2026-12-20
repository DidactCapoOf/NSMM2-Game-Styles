import struct
def yaz0(d):
    size = struct.unpack_from('>I', d, 4)[0]
    src, out = 16, bytearray()
    while len(out) < size:
        code = d[src]; src += 1
        for bit in range(8):
            if len(out) >= size: break
            if code & (0x80 >> bit):
                out.append(d[src]); src += 1
            else:
                b1, b2 = d[src], d[src + 1]; src += 2
                dist = ((b1 & 15) << 8 | b2) + 1
                n = b1 >> 4
                if n == 0: n = d[src] + 0x12; src += 1
                else: n += 2
                for _ in range(n): out.append(out[-dist])
    return bytes(out)


def yaz0_store(d, align=0):
    """Yaz0 with every byte a literal (valid, no compression)."""
    out = bytearray(b'Yaz0' + struct.pack('>II', len(d), align) + b'\0' * 4)
    for i in range(0, len(d), 8):
        chunk = d[i:i + 8]
        out.append(0xff if len(chunk) == 8 else (0xff << (8 - len(chunk))) & 0xff)
        out += chunk
    return bytes(out)
