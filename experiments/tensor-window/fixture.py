"""Create a deterministic unaligned test range and a separate advisory lock."""
from pathlib import Path
import hashlib
buf=bytes((i*131 ^ (i>>9) ^ (i>>17)) & 255 for i in range(262144))
h=hashlib.sha256()
with Path('sample.bin').open('xb') as f:
    f.write(b'X'*37)
    for _ in range(56):
        f.write(buf)
        h.update(buf)
    f.write(buf[:65536])
    h.update(buf[:65536])
Path('test.lock').touch(exist_ok=False)
print(h.hexdigest())
