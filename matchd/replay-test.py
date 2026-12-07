#!/usr/bin/env python3
"""Offline check of the matcher engine on a recorded session.

  replay-test.py <engine-cmd...> -- <dark.bin> <enroll_dir> <genuine_dir> [impostor_dir]

Drives gm168-matchd-engine.exe over stdio (or, with --socket PATH, the daemon) the way
the driver does: one enrolment frame per touch, verify frame by frame until a match.
Frames are <prefix>-<seq>-raw.bin; touches are split on capture-time gaps > 0.7 s.
"""
import glob, os, socket, struct, subprocess, sys

OP_INIT, OP_QUALITY, OP_EBEGIN, OP_EADD, OP_EFINISH, OP_IDENTIFY, OP_PING = range(1, 8)

class Engine:
    def __init__(self, cmd=None, sock=None):
        if sock:
            self.s = socket.socket(socket.AF_UNIX); self.s.connect(sock)
            self.r = self.s.makefile('rb'); self.w = self.s.makefile('wb')
        else:
            self.p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
            self.r, self.w = self.p.stdout, self.p.stdin
    def call(self, op, payload=b''):
        self.w.write(struct.pack('<II', op, len(payload)) + payload); self.w.flush()
        hdr = self.r.read(8)
        if len(hdr) != 8: raise RuntimeError('engine went away')
        st, n = struct.unpack('<iI', hdr)
        return st, self.r.read(n) if n else b''

def touches(d):
    fs = sorted(glob.glob(os.path.join(d, '*-raw.bin')), key=lambda f: os.stat(f).st_mtime_ns)
    out, last = [], None
    for f in fs:
        t = os.stat(f).st_mtime_ns / 1e9
        if last is None or t - last > 0.7: out.append([])
        out[-1].append(f); last = t
    return out

def main():
    a = sys.argv[1:]
    if a[0] == '--socket': eng = Engine(sock=a[1]); rest = a[2:]
    else: i = a.index('--'); eng = Engine(cmd=a[:i]); rest = a[i + 1:]
    dark, enroll, genuine = rest[:3]; impostor = rest[3] if len(rest) > 3 else None
    st, ver = eng.call(OP_INIT, open(dark, 'rb').read()); assert st == 0, st
    print('engine', ver.decode())
    assert eng.call(OP_EBEGIN)[0] == 0
    added = 0
    for t in touches(enroll):
        if added >= 12: break
        best = None
        for f in t:
            st, q = eng.call(OP_QUALITY, open(f, 'rb').read())
            if st == 0 and q[2] and (best is None or (q[1], q[0]) >= best[0]): best = ((q[1], q[0]), f)
        if not best: print('  enroll touch skipped (poor image)'); continue
        st, r = eng.call(OP_EADD, open(best[1], 'rb').read() + bytes(4))
        print('  enroll', os.path.basename(best[1]), {0: 'ok', 4: 'poor', 6: 'DUPLICATE'}.get(st, st),
              'q', r[0], 'cov', r[1], 'count', r[2], 'overlap', r[4], r[5]); added += st == 0
    st, tmpl = eng.call(OP_EFINISH); assert st == 0, st
    print('template', len(tmpl), 'bytes from', added, 'touches')

    def run(d, name, study):
        nonlocal tmpl
        acc = retry = 0; ts = touches(d)
        for t in ts:
            verdict = 'retry'; best = None
            for f in t:
                req = open(f, 'rb').read() + bytes([study, 0, 0, 0]) + struct.pack('<II', 1, len(tmpl)) + tmpl
                st, r = eng.call(OP_IDENTIFY, req); assert st == 0, st
                idx, score, q, cov, usable, upd = struct.unpack('<iiBBBB', r[:12])
                if idx < 0 and not usable: continue
                verdict = 'reject'; best = max(best or -99, score)
                if idx >= 0:
                    verdict = 'ACCEPT'
                    if upd: n, = struct.unpack('<I', r[12:16]); tmpl = r[16:16 + n]
                    break
            acc += verdict == 'ACCEPT'; retry += verdict == 'retry'
        print('%s: accepted %d/%d touches, %d poor-image retries, template now %d bytes' % (name, acc, len(ts), retry, len(tmpl)))
    run(genuine, 'genuine ', 1)
    if impostor: run(impostor, 'impostor', 1)

main()
