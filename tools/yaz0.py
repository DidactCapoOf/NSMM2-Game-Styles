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


def yaz0_compress(d, align=0, chain=256):
    """(2026-12-24) Real Yaz0 compression: greedy with one-step lazy matching, hash chains over 3-byte prefixes
    (window 4096, matches 3..273). Output size close to Nintendo's (Env/Cmn_DV.szs: see env_nofog.py)."""
    n = len(d)
    head = {}
    prev = [-1] * n

    def insert(i):
        if i + 3 <= n:
            k = d[i:i + 3]
            prev[i] = head.get(k, -1)
            head[k] = i

    def find(i):
        if i + 3 > n:
            return 0, 0
        best_len, best_dist = 0, 0
        j = head.get(d[i:i + 3], -1)
        lim = min(273, n - i)
        c = chain
        while j >= 0 and i - j <= 4096 and c:
            if d[j + best_len] == d[i + best_len] if best_len < lim else False:
                L = 3
                while L < lim and d[j + L] == d[i + L]:
                    L += 1
                if L > best_len:
                    best_len, best_dist = L, i - j
                    if L == lim:
                        break
            j = prev[j]; c -= 1
        return (best_len, best_dist) if best_len >= 3 else (0, 0)

    out = bytearray(b'Yaz0' + struct.pack('>II', n, align) + b'\0' * 4)
    i = 0
    while i < n:
        flag_pos = len(out); out.append(0); flag = 0
        for bit in range(8):
            if i >= n:
                break
            L, dist = find(i)
            if L:
                insert(i)
                L2, _ = find(i + 1) if i + 1 < n else (0, 0)
                if L2 > L + 1:
                    flag |= 0x80 >> bit; out.append(d[i]); i += 1
                    continue
                dd = dist - 1
                if L >= 0x12:
                    out += bytes([dd >> 8, dd & 0xff, L - 0x12])
                else:
                    out += bytes([((L - 2) << 4) | (dd >> 8), dd & 0xff])
                for k in range(1, L):
                    insert(i + k)
                i += L
            else:
                insert(i)
                flag |= 0x80 >> bit; out.append(d[i]); i += 1
        out[flag_pos] = flag
    return bytes(out)
