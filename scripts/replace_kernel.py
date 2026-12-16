#!/usr/bin/env python3
"""用已有 boot.img 的 header/cmdline/ramdisk，只替换内核部分。"""
import struct, hashlib, sys

base_img, new_kernel, out_img = sys.argv[1], sys.argv[2], sys.argv[3]

d = bytearray(open(base_img, 'rb').read())
hdr = d[:1632]
ks, ka, rs, ra, ss, sa, ta, ps = struct.unpack('<8I', hdr[8:40])

ko = ((ps - 1 + ka) // ps) * ps
ro = ko + ((ks + ps - 1) // ps) * ps
ramdisk = bytes(d[ro:ro + rs])

k = open(new_kernel, 'rb').read()

# 更新 kernel size 与 kernel_id（sha1）
struct.pack_into('<I', d, 8, len(k))
sha = hashlib.sha1()
sha.update(k)
sha.update(struct.pack('<I', len(k)))
sha.update(ramdisk)
sha.update(struct.pack('<I', len(ramdisk)))
sha.update(b'')
sha.update(struct.pack('<I', 0))
d[576:608] = sha.digest()[:8].ljust(32, b'\x00')

def pad(x):
    rem = len(x) % ps
    return bytes(x) if rem == 0 else bytes(x) + b'\x00' * (ps - rem)

img = pad(d[:1632]) + pad(k) + pad(ramdisk)
open(out_img, 'wb').write(img)

# 自检
chk = open(out_img, 'rb').read()
nks, nka, nrs, nra, nss, nsa, nta, nps = struct.unpack('<8I', chk[8:40])
assert nks == len(k) and nka == ka and nps == ps
print(f"ok: kernel={nks} ({nks/1048576:.2f} MiB) ramdisk={nrs} "
      f"total={len(img)/1048576:.2f} MiB cmdline={chk[64:64+512].rstrip(bytes(1)).decode()}")
