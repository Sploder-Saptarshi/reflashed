import sys
def rd(p):
    d = open(p, 'rb').read(); parts = d.split(b'\n', 3); w, h = map(int, parts[1].split()); return w, h, parts[3]
a, b = rd(sys.argv[1]), rd(sys.argv[2]); tol = int(sys.argv[3]) if len(sys.argv) > 3 else 2
if a[:2] != b[:2]: print('size mismatch', a[:2], b[:2]); sys.exit(1)
n = sum(1 for i in range(0, len(a[2]), 3) if max(abs(a[2][i + k] - b[2][i + k]) for k in range(3)) > tol)
print(f'{n} differing pixels of {a[0]*a[1]}'); sys.exit(0 if n == 0 else 1)
