#!/usr/bin/env python3
"""Checks the security-critical parts: the C and Python crypto agree, bad peers are refused, and the SD card guard holds.
Run with: python tests/test_link.py   (needs gcc)"""
import asyncio, ctypes, hashlib, json, os, random, struct, subprocess, sys, tempfile, time
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
T = tempfile.mkdtemp()
os.environ["CLAUDS_HOME"] = os.path.join(T, "home")
os.environ.pop("CLAUDS_KEY", None)
os.environ["CLAUDS_FAKE_STT"] = "hi"
sys.path.insert(0, os.path.join(R, "bridge"))
import clauds_bridge as b

with open(os.path.join(T, "stub.c"), "w") as f:
    f.write('#include "plat.h"\n#include "romfs.h"\n#include <stdio.h>\nconst char *plat_sd = "%s/sd";\nuint32_t plat_ms(void) { static uint32_t n; return ++n; }\nconst char *plat_internal(int twl) { return twl ? 0 : "%s/nand"; }\nconst char *plat_game_err; static FILE *g;\nint plat_game(uint64_t id, int update) { if (!id) { rom_close(); if (g) fclose(g); g = 0; return 0; } if (g) return 1; return (g = fopen("%s/g.romfs", "rb")) && !(plat_game_err = rom_open()); }\n'
            'int plat_game_read(uint64_t at, void *o, size_t n) { return g && !fseek(g, at, SEEK_SET) && fread(o, 1, n, g) == n; }\n' % (T, T, T))
S = os.path.join(R, "3ds", "source")
subprocess.check_call(["gcc", "-shared", "-fPIC", "-O1", "-std=gnu11", "-I" + S, S + "/crypto.c", S + "/sdcard.c", S + "/romfs.c", T + "/stub.c", "-o", T + "/lib.so"])
c = ctypes.CDLL(T + "/lib.so")
n = 0


def ok(cond, what):
    global n
    n += 1
    if not cond:
        sys.exit("FAILED: " + what)


def buf(x):
    return (ctypes.c_uint8 * len(x)).from_buffer_copy(x)


def romfs(files, ivfc=True):
    """A game's RomFS, laid out as the console's own tools do: hashes, then folder table, file table and data."""
    N, dirs = 0xFFFFFFFF, {"": ([], [])}
    for p in files:
        parts = p.split("/")
        for i in range(1, len(parts)):
            d = "/".join(parts[:i])
            if d not in dirs:
                dirs[d] = ([], [])
                dirs["/".join(parts[:i - 1])][0].append(d)
        dirs["/".join(parts[:-1])][1].append(p)
    pad = lambda x: x + bytes(-len(x) % 4)
    name = lambda p: p.split("/")[-1].encode("utf-16-le")
    at, fat, pos, end, data = {}, {}, 0, 0, b""
    for d in dirs:
        at[d], pos = pos, pos + 0x18 + len(pad(name(d)))
    order = [f for d in dirs for f in dirs[d][1]]
    for f in order:
        fat[f], end = end, end + 0x20 + len(pad(name(f)))
    after = lambda x, group, where: where[group[group.index(x) + 1]] if x != group[-1] else N
    dt = ft = b""
    for d, (sub, own) in dirs.items():
        up = d.rpartition("/")[0] if d else ""
        dt += struct.pack("<6I", at[up], after(d, dirs[up][0], at) if d else N, at[sub[0]] if sub else N, fat[own[0]] if own else N, N, len(name(d))) + pad(name(d))
        for f in own:
            data += bytes(-len(data) % 16)
            ft += struct.pack("<IIQQII", at[d], after(f, own, fat), len(data), len(files[f]), N, len(name(f))) + pad(name(f))
            data += files[f]
    a, z = 0x28 + 4, 0x28 + 4 + len(dt) + 4
    l3 = struct.pack("<10I", 0x28, 0x28, 4, a, len(dt), a + len(dt), 4, z, len(ft), z + len(ft)) + bytes(4) + dt + bytes(4) + ft + data
    if not ivfc:
        return l3
    head = b"IVFC" + struct.pack("<II", 0x10000, 0x20) + bytes(0x40) + struct.pack("<I", 12) + bytes(0x10)
    return head[:0x60] + bytes(0x1000 - 0x60) + l3


# X25519: RFC 7748 vector, then C against Python on random input
v = b.x25519(bytes.fromhex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4"), bytes.fromhex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c"))
ok(v.hex() == "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552", "X25519 vector")
for _ in range(20):
    k, p, o = os.urandom(32), os.urandom(32), (ctypes.c_uint8 * 32)()
    c.x25519(o, buf(k), buf(p))
    ok(bytes(o) == b.x25519(k, p), "X25519 C = Python")

# frames: same ciphertext and tag from both sides, at awkward sizes
key = os.urandom(32)
ch, st = b.Channel(key), ctypes.create_string_buffer(4096)
c.channel_init(st, buf(key))
for size in (1, 31, 32, 33, 64, 1000, 70001):
    d, tag = os.urandom(size), (ctypes.c_uint8 * 16)()
    x = buf(d)
    c.channel_xor(st, x, ctypes.c_size_t(size))
    c.channel_tag(st, x, ctypes.c_size_t(size), tag)
    ok(bytes(x) == ch.xor(d), "encryption at %d bytes" % size)
    ok(bytes(tag) == ch.tag(bytes(x)), "tag at %d bytes" % size)

# the SD card guard
c.sd_can_write.argtypes = c.sd_can_read.argtypes = [ctypes.c_char_p]
for p in ("/3ds/Demo/Demo.3dsx", "/3DS/x.txt", "/Themes/a/b.bin", "/splashes/top.bin", "/luma/titles/0004000000055D00/code.ips", "/LUMA/Titles/0004000000055d00/ROMFS/a/b.bin", "/luma/titles/0004000000055D00/locale.txt", "/luma/plugins/0004000000055D00/p.3gx"):
    ok(c.sd_can_write(p.encode()), "should allow " + p)
for p in ("/boot.firm", "/boot.3dsx", "/luma/config.ini", "/LUMA/x", "/Nintendo 3DS/a", "/gm9/x", "/3ds/../boot.firm", "/3ds/./x", "/3ds//x", "/3ds/", "/3ds", "/3ds/ClauDS/config.txt", "/3ds/clauds/ClauDS.3dsx",
          "/3ds/ClauDS", "/3ds/CLAUDS~1/config.txt", "/3ds/ClauDS./config.txt", "/3ds/ClauDS /config.txt", "3ds/x", "", "/3ds/a:b", "/3ds/a\\..\\..\\boot.firm", "/3ds/x\n", "/3dsx/y", "/luma/titles/0004000000055D00/x.txt", "/luma/titles/0004000000055D00/romfs", "/luma/titles/0004000000055D00/romfs/", "/luma/titles/0004000000055D00/romfs/../../../boot.firm", "/luma/titles/0004000000055D00",
          "/luma/titles/0004001000021000/code.ips", "/luma/titles/0004013000008002/code.ips", "/luma/titles/0004003000008F02/romfs/a", "/luma/titles/000400000FC1D500/code.ips", "/luma/titles/000400000fc1d500/code.ips", "/luma/titles/0004000000055D0/code.ips",
          "/luma/titles/0004000000055D000/code.ips", "/luma/titles/00040000GG055D00/code.ips", "/luma/sysmodules/0004013000008002.ips", "/luma/plugins/default.3gx", "/luma/plugins/0004000000055D00/a.txt", "/luma/plugins/0004000000055D00/.3gx", "/luma/plugins/0004000000055D00/a/b.3gx", "/luma/payloads/x.firm", "sdmc:/3ds/x", "/3ds/" + "a" * 300):
    ok(not c.sd_can_write(p.encode()), "should refuse writing " + repr(p[:40]))
for p in ("/3ds/ClauDS/config.txt", "/3DS/CLAUDS/CONFIG.TXT", "/3ds/ClauDS/./config.txt", "/3ds/CLAUDS~1/CONFIG.TXT", "/3ds//ClauDS/config.txt"):
    ok(not c.sd_can_read(p.encode()), "should refuse reading " + p)
c.sd_write.restype = c.sd_delete.restype = ctypes.c_char_p
c.sd_write.argtypes, c.sd_delete.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t], [ctypes.c_char_p]
os.makedirs(T + "/sd")
ok(c.sd_write(b"/3ds/A/f.txt", b"one", 3) is None and c.sd_write(b"/3ds/A/f.txt", b"two", 3) is None, "write twice")
ok(open(T + "/sd/3ds/A/f.txt").read() == "two", "new contents")
os.makedirs(T + "/nand/private"), os.makedirs(T + "/nand/rw/sys")
for f in ("rw/sys/log.txt", "private/movable.sed"):
    with open(T + "/nand/" + f, "w") as h:
        h.write("inside")
c.sd_read.restype, c.sd_read.argtypes = ctypes.c_void_p, [ctypes.c_char_p, ctypes.POINTER(ctypes.c_size_t), ctypes.c_size_t]
size = ctypes.c_size_t()
ok(c.sd_can_read(b"nand:/rw/sys/log.txt") and c.sd_can_read(b"nand:/") and ctypes.string_at(c.sd_read(b"nand:/rw/sys/log.txt", ctypes.byref(size), 100), 6) == b"inside", "internal storage can be read")
ok(not c.sd_read(b"twl:/x", ctypes.byref(size), 100), "internal storage that won't open is just missing")
for p in (b"game:/0004000000055D00/../../sd/3ds/ClauDS/config.txt", b"game:/0004001000021000/a", b"game:/x", b"game:/0004000000055D00", b"update:/000400000FC1D500/a", b"nand:/private/movable.sed", b"NAND:/private/MOVABLE.SED", b"nand:/rw/sys/SecureInfo_A", b"nand:/data/ab/sysdata/00010038/00000000", b"nand:/../sd/x", b"nand:x", b"sdmc:/3ds/ClauDS/config.txt"):
    ok(not c.sd_can_read(p), "should refuse reading " + repr(p))
for p in (b"game:/0004000000055D00/a.bin", b"update:/0004000000055D00/a.bin", b"nand:/rw/sys/log.txt", b"nand:/new.txt", b"NAND:/3ds/x", b"nand:/3ds/x", b"twl:/3ds/x", b"/nand:/3ds/x", b"/3ds/nand:/x"):
    ok(not c.sd_can_write(p) and c.sd_write(p, b"x", 1) is not None and c.sd_delete(p) is not None, "internal storage is never written: " + repr(p))
ok(sorted(os.path.join(d, f)[len(T):] for d, _, fs in os.walk(T + "/nand") for f in fs) == ["/nand/private/movable.sed", "/nand/rw/sys/log.txt"] and open(T + "/nand/rw/sys/log.txt").read() == "inside", "and is unchanged")
c.sd_write_start.restype, c.sd_write_start.argtypes = ctypes.c_char_p, [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t]
c.sd_write_step.argtypes = [ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t), ctypes.POINTER(ctypes.c_char_p)]
big, done, err, seen = os.urandom(100000), ctypes.c_size_t(), ctypes.c_char_p(), []
ok(c.sd_write_start(b"/3ds/A/big.3dsx", big, len(big)) is None and c.sd_write_start(b"/3ds/A/x", b"x", 1) is not None, "one slow write at a time")
while not c.sd_write_step(32768, ctypes.byref(done), ctypes.byref(err)):
    seen.append(done.value)
    ok(not os.path.exists(T + "/sd/3ds/A/big.3dsx"), "a half-written file never has the real name")
ok(seen == [32768, 65536, 98304] and err.value is None and open(T + "/sd/3ds/A/big.3dsx", "rb").read() == big, "written in slices, with progress")
ok(c.sd_delete(b"/3ds/A/f.txt") is None and not os.path.exists(T + "/sd/3ds/A/f.txt"), "delete")
ok(sorted(open(os.path.join(T, "sd/3ds/ClauDS/backup", f)).read() for f in os.listdir(T + "/sd/3ds/ClauDS/backup")) == ["one", "two"], "backups of both versions")

# a game's own files
c.sd_list.restype, c.sd_list.argtypes = ctypes.c_void_p, [ctypes.c_char_p, ctypes.POINTER(ctypes.c_size_t)]
c.sd_exists.argtypes, c.plat_game.argtypes = [ctypes.c_char_p, ctypes.c_void_p], [ctypes.c_uint64, ctypes.c_int]
G = b"game:/0004000000055D00"
listed = lambda p: (lambda q: ctypes.string_at(q, size.value).decode() if q else None)(c.sd_list(G + p, ctypes.byref(size)))
got = lambda p: (lambda q: ctypes.string_at(q, size.value) if q else None)(c.sd_read(G + p, ctypes.byref(size), 1 << 20))


def game(image):
    c.plat_game(0, 0)
    with open(T + "/g.romfs", "wb") as f:
        f.write(image)


own = {"top.bin": os.urandom(5000), "msg/EU_English/m.dat": b"hello", "msg/EU_English/empty": b"", "msg/é日😀.txt": b"names", "z/a/b/c/deep.bin": os.urandom(70001)}
for wrapped in (True, False):
    game(romfs(own, wrapped))
    ok(listed(b"/") == "msg/\nz/\ntop.bin\t5000\n" and listed(b"/msg") == "EU_English/\né日😀.txt\t5\n" and listed(b"/msg/EU_English/") == "m.dat\t5\nempty\t0\n", "a game's folders")
    ok(all(got(b"/" + p.encode()) == d for p, d in own.items()), "a game's files read back the same")
    ok(got(b"/top") is None and got(b"/top.bin/x") is None and got(b"/msg") is None and listed(b"/top.bin") is None and listed(b"/no") is None and c.sd_exists(G + b"/z/a", None) == 2, "what isn't there isn't found")
rng, good = random.Random(4), bytearray(romfs({k: v[:40] for k, v in own.items()}))
for i in range(3000):  # damaged on purpose: it may find nothing, but it can't crash or hang
    bad = bytearray(good)
    for _ in range(rng.randint(1, 6)):
        k = rng.choice((rng.randrange(0x60), rng.randrange(0x1000, len(bad) - 4)))
        bad[k:k + 4] = struct.pack("<I", rng.choice((0, 1, 4, 0xFFFFFFFF, 0x7FFFFFFF, 0xFFFFFFF0, rng.randrange(400), rng.getrandbits(32))))
    game(bad[:rng.choice((len(bad), rng.randrange(len(bad))))])
    listed(b"/"), listed(b"/msg/EU_English"), got(b"/z/a/b/c/deep.bin")
ok(True, "damaged games are survived")
c.plat_game(0, 0)

# how much of the plan is used
rows = b.usage_rows({"limits": [{"kind": "session", "percent": 33.8, "resets_at": "2020-01-01T10:00:00+00:00"}, {"kind": "weekly_all", "percent": 20, "resets_at": None}, {"kind": "weekly_scoped", "percent": 0, "scope": {"model": {"display_name": "Fable"}}}, {"kind": "new_thing", "percent": 5}, None, {"kind": "session"}]})
ok([r[:2] for r in rows] == [("Session", "34"), ("Week", "20"), ("Fable", "0")] and rows[0][2].startswith("Resets ") and rows[1][2] == "", "usage: %r" % rows)
ok([r[:2] for r in b.usage_rows({"five_hour": {"utilization": 7}, "seven_day": None, "seven_day_opus": {"utilization": 91.2}})] == [("Session", "7"), ("Opus", "91")] and b.usage_rows(None) == b.usage_rows({}) == [], "usage from older versions, or none")


async def net():
    cfg = b.Config()
    br = b.Bridge(cfg)
    b.log = lambda *a: None
    srv = await asyncio.start_server(br.client, "127.0.0.1", 0)
    port = srv.sockets[0].getsockname()[1]
    dial = lambda: asyncio.open_connection("127.0.0.1", port)

    async def closed(r):
        try:
            return await asyncio.wait_for(r.read(100), 3) == b""
        except ConnectionError:
            return True

    async def session(key, sid=None):
        r, w = await dial()
        cn = os.urandom(16)
        w.write(b"CDS1" + cn + (sid or hashlib.sha256(b"id" + key).digest()[:8]))
        a = await asyncio.wait_for(r.read(48), 3)
        return r, w, cn, a

    r, w, _, a = await session(os.urandom(32))
    ok(a == b"", "an unknown console is refused")

    async def pair(answer, tamper=False, wrong=False):
        r, w = await dial()
        sk, cn = os.urandom(32), os.urandom(16)
        pk = b.x25519(sk, (9).to_bytes(32, "little"))
        w.write(b"CDP1" + hashlib.sha256(b"commit" + pk + cn).digest())
        try:
            a = await asyncio.wait_for(r.readexactly(48), 3)
        except (asyncio.IncompleteReadError, ConnectionError):
            return None
        if tamper:  # a different key from the one committed to
            pk = b.x25519(os.urandom(32), (9).to_bytes(32, "little"))
        w.write(pk + cn)
        tr = pk + cn + a
        m = b.mac(b.x25519(sk, a[:32]), b"pair", tr)
        w.write(b.mac(m, b"console ok") if not wrong else os.urandom(32))
        await asyncio.sleep(.3)
        br.typed(answer)
        try:
            proof = await asyncio.wait_for(r.readexactly(32), 3)
        except (asyncio.IncompleteReadError, ConnectionError):
            return None
        ok(proof == b.mac(m, b"bridge ok"), "the bridge proves itself")
        return b.mac(m, b"device key")

    out, sys.stdout = sys.stdout, open(os.devnull, "w")
    ok(await pair("y") is None, "pairing is refused while closed")
    br.pair_until = time.time() + 60
    ok(await pair("n") is None, "answering no refuses")
    ok(await pair("y", tamper=True) is None, "a changed key is refused")
    ok(await pair("y", wrong=True) is None, "a wrong confirmation is refused")
    ok(not cfg.keys(), "none of those left a key behind")
    key = await pair("y")
    ok(key and list(cfg.keys().values()) == [key], "pairing works")
    ok(await pair("y") is None, "pairing closes after one console")
    sys.stdout = out

    async def connect():
        r, w, cn, a = await session(key)
        ok(a[16:] == b.mac(key, b"srv", cn, a[:16]), "the bridge knows the key")
        w.write(b.mac(key, b"cli", cn, a[:16]))
        l = b.Link(r, w)
        l.tx, l.rx = b.Channel(b.mac(key, b"c2s", cn, a[:16])), b.Channel(b.mac(key, b"s2c", cn, a[:16]))
        l.send("H", "1")
        ok((await asyncio.wait_for(l.recv(), 3))[0] == "I", "a paired console connects")
        return l

    r, w, cn, a = await session(key)
    w.write(os.urandom(32))
    ok(await closed(r), "knowing the id but not the key is refused")
    l = await connect()
    l.tx.seq += 1  # as if a frame had been dropped or replayed
    l.send("K")
    ok(await closed(l.r), "a frame out of order ends the connection")
    l = await connect()
    l.w.write(b"\xff\xff\xff\xff")
    ok(await closed(l.r), "an oversized frame ends the connection")
    l = await connect()
    with cfg.change() as d:
        d["devices"].clear()
    l.send("K")
    ok(await closed(l.r), "an unpaired console is cut off")
    srv.close()

asyncio.run(net())


async def keys():
    """The real app, built for this computer, against a real bridge."""
    src = [os.path.join(d, f) for d in (S, S + "/quirc") for f in sorted(os.listdir(d)) if f.endswith(".c") and f != "main.c"]
    subprocess.check_call(["gcc", "-O1", "-std=gnu11", "-w", "-I" + S, *src, os.path.join(R, "host", "plat_host.c"), "-lm", "-o", T + "/app"])
    with open(T + "/weak.c", "w") as f:
        f.write('#include "net.h"\n#include "plat.h"\n#include <stdio.h>\n#include <stdlib.h>\n#include <time.h>\nint app_dirty;\nuint32_t plat_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }\n'
                'int plat_random(void *p, size_t n) { for (size_t i = 0; i < n; i++) ((char *)p)[i] = i; return 0; }\nvoid net_on_frame(char t, char *d, size_t n) {}\n'
                'int main(int c, char **v) { net_pair("127.0.0.1", atoi(v[1])); uint32_t t = plat_ms(); while (net_state != NET_OFF && plat_ms() - t < 3000) net_tick(plat_ms()); puts(net_error); }\n')
    subprocess.check_call(["gcc", "-std=gnu11", "-w", "-I" + S, T + "/weak.c", S + "/net.c", S + "/crypto.c", "-o", T + "/weak"])
    first = os.urandom(32)
    cfg = b.Config()
    with cfg.change() as d:
        d["devices"], d["updates"] = [], False
    cfg.add_device(first, "Test")
    br, said = b.Bridge(cfg), []
    version, keep, b.log = b.VERSION, b.log, lambda *a: said.append(" ".join(map(str, a)))
    srv = await asyncio.start_server(br.client, "127.0.0.1", 0)
    port = srv.sockets[0].getsockname()[1]
    sd = T + "/card/3ds/ClauDS"
    os.makedirs(sd)

    def write(key):
        with open(sd + "/config.txt", "w") as f:
            f.write("key=%s\nhost=127.0.0.1:%d\n" % (key.hex(), port))

    def saved():
        return dict(x.split("=", 1) for x in open(sd + "/config.txt").read().split())

    async def app(ms=2500, keys=""):
        p = await asyncio.create_subprocess_exec(T + "/app", stdin=-1, stdout=-3, cwd=T, env={**os.environ, "CLAUDS_SD": T + "/card"})
        t = asyncio.create_task(p.communicate((keys + "wait %d\nquit\n" % ms).encode()))
        up = None  # the last connection it made
        while not t.done():
            up = br.link or up
            await asyncio.sleep(.02)
        await asyncio.sleep(.2)
        return up
    dev = lambda: b.Config().d["devices"][0]
    write(first)
    up = await app()
    k1 = saved()["key"]
    ok(up and k1 != first.hex() and dev()["key"] == k1 and "next" not in dev() and up.key.hex() == k1, "after pairing, both sides move to the same new key")
    ok(saved()["v2"] == "1" and not os.path.exists(sd + "/config.new") and list(b.Config().keys().values()) == [bytes.fromhex(k1)], "the old key is gone from both sides")
    ok(await app() and saved()["key"] == k1, "nothing changes without an update")
    b.VERSION += "-new"
    ok(await app() and saved()["key"] != k1 and dev()["key"] == saved()["key"], "an update changes the key")
    now = bytes.fromhex(saved()["key"])
    write(first)
    ok(not await app(1500) and saved()["key"] == first.hex(), "an old key is refused")

    write(now)
    b.VERSION += "-again"
    os.chmod(sd, 0o500)
    if not os.access(sd, os.W_OK):  # not when run as root
        up = await app()
        ok(up and saved()["key"] == now.hex() and up.key == now and now in b.Config().keys().values(), "a console that can't save keeps working with its key")
    os.chmod(sd, 0o700)
    os.rename(sd + "/config.txt", sd + "/config.new")
    ok(await app() and saved()["key"] == dev()["key"] != now.hex(), "power lost while saving doesn't lose the pairing")

    r, w = await asyncio.open_connection("127.0.0.1", port)  # a one-time key chosen to make the shared secret zero
    k = bytes.fromhex(dev()["key"])
    w.write(b"CDS2" + os.urandom(16) + bytes(32) + hashlib.sha256(b"id" + k).digest()[:8])
    ok(await asyncio.wait_for(r.read(100), 3) == b"", "a zero one-time key is refused")

    async def old_bridge(self, keys):
        raise ValueError("not a ClauDS console")
    real, b.Link.handshake2 = b.Link.handshake2, old_bridge
    ok(not await app(3000), "a console never goes back to the older exchange with a bridge that had the new one")
    write(k)
    with open(sd + "/config.txt", "a") as f:
        f.write("host=127.0.0.1:1\n")  # a second address, where nothing answers
    up = await app(3000)
    ok(up and up.next is None and saved()["key"] == k.hex(), "a new app still reaches an older bridge")
    b.Link.handshake2, b.log, b.VERSION = real, keep, version
    write(k)
    await app()
    k = saved()["key"]
    up = await app(2500, "wait 1500\npress SELECT\nwait 200\npress A\n")
    ok(up and saved()["key"] == dev()["key"] != k and up.key.hex() == dev()["key"], "the key can be changed on the console")
    k = saved()["key"]
    await app(1500, "wait 1500\npress SELECT\nwait 200\npress Y\nwait 200\npress A\n")
    ok(not b.Config().keys() and k not in open(sd + "/config.txt").read(), "unpairing removes the key from both sides")
    cfg.add_device(bytes.fromhex(k), "Test")
    p = await asyncio.create_subprocess_exec(T + "/weak", str(port), stdout=-1)
    ok(b"safe key" in (await asyncio.wait_for(p.communicate(), 10))[0], "no key is made from guessable numbers")
    srv.close()
    with cfg.change() as d:
        d["devices"] = []

asyncio.run(keys())


async def mods():
    """Claude's own tools, through a real bridge, to the real app."""
    game, card, work = "0004000000055D00", T + "/card", T + "/work"
    live, kept = "%s/luma/titles/%s" % (card, game), card + "/3ds/ClauDS/backup"
    key, cfg = os.urandom(32), b.Config()
    with cfg.change() as d:
        d["devices"], d["updates"] = [], False
    cfg.add_device(key, "Test")
    br, keep, b.log = b.Bridge(cfg), b.log, lambda *a: None
    srv, tools = await asyncio.start_server(br.client, "127.0.0.1", 0), await asyncio.start_server(br.mcp_client, "127.0.0.1", 0, limit=16 << 20)
    with open(card + "/3ds/ClauDS/config.txt", "w") as f:
        f.write("key=%s\nhost=127.0.0.1:%d\n" % (key.hex(), srv.sockets[0].getsockname()[1]))
    env = {**os.environ, "CLAUDS_SD": card, "CLAUDS_GAME": T + "/game.romfs", "CLAUDS_MCP": "%d:%s" % (tools.sockets[0].getsockname()[1], br.mcp_token)}

    def make(folder, files):
        for p, d in files.items():
            os.makedirs(os.path.dirname("%s/%s/%s" % (work, folder, p)), exist_ok=True)
            with open("%s/%s/%s" % (work, folder, p), "wb") as f:
                f.write(d)

    def tree(root):
        return {os.path.relpath(os.path.join(d, f), root): open(os.path.join(d, f), "rb").read() for d, _, fs in os.walk(root) for f in fs}

    async def use(press, tool, **a):
        """Calls one tool while someone at the console presses something."""
        p = await asyncio.create_subprocess_exec(T + "/app", stdin=-1, stdout=-3, cwd=T, env=env)
        t = time.time()
        while not (br.link and br.link.hello) and time.time() - t < 10:
            p.stdin.write(b"wait 50\n")
            await asyncio.sleep(.05)
        m = await asyncio.create_subprocess_exec(sys.executable, os.path.join(R, "bridge", "clauds_bridge.py"), "mcp", stdin=-1, stdout=-1, cwd=work, env=env)
        out = asyncio.create_task(m.communicate(json.dumps({"id": 1, "method": "tools/call", "params": {"name": tool, "arguments": a}}).encode() + b"\n"))
        while not br.fileops and not out.done():
            p.stdin.write(b"wait 50\n")
            await asyncio.sleep(.05)
        p.stdin.write(b"wait 700\n" + press)
        while not out.done() and time.time() - t < 40:
            p.stdin.write(b"wait 50\n")
            await asyncio.sleep(.05)
        r = json.loads((await out)[0])["result"]
        await p.communicate(b"quit\n")
        ok(p.returncode == 0, "the app closed normally")
        while br.link:
            await asyncio.sleep(.02)
        return not r["isError"], r["content"][0]["text"]

    first = {"code.ips": b"PATCHfirstEOF", "romfs/a/big.bin": os.urandom(700000), "romfs/empty": b"", **{"romfs/many/%02d" % i: b"%d" % i for i in range(40)}, "romfs/z-empty": b""}
    second = {"romfs/one.bin": os.urandom(256 << 10)}  # ends exactly where a piece does
    make("one", {**first, "README.txt": b"hello", ".DS_Store": b""})
    make("two", second)
    make("bad", {"readme.txt": b"x"})
    os.makedirs(card + "/luma", exist_ok=True)
    with open(card + "/luma/config.ini", "w") as f:
        f.write("[boot]\nenable_game_patching = 0\n")
    good, t = await use(b"press B\n", "console_mod_install", folder="one", title_id=game, reason="Test")
    ok(not good and "said no" in t and not os.path.exists(live), "a refused mod changes nothing")
    good, t = await use(b"press A\n", "console_mod_install", folder="one", title_id=game.lower(), reason="Test")
    ok(good and tree(live) == first and "README.txt" in t and "is OFF" in t, "a mod arrives whole, and Claude hears that patching is off: " + t)
    with open(card + "/luma/config.ini", "w") as f:
        f.write("[boot]\nenable_game_patching = 1\n")
    good, t = await use(b"press A\n", "console_mod_install", folder="two", title_id=game, reason="Test")
    ok(good and tree(live) == second and "is on" in t and [tree(kept + "/" + x) for x in os.listdir(kept) if x.endswith("-mods-" + game)] == [first], "a second mod replaces it, and the first is kept: " + t)
    good, t = await use(b"press A\n", "console_mod_restore", title_id=game, reason="Test")
    ok(good and tree(live) == first, "the first comes back")
    good, t = await use(b"press A\n", "console_mod_restore", title_id=game, reason="Test")
    ok(good and tree(live) == second, "and restoring again swaps them")
    good, t = await use(b"press A\n", "console_mod_remove", title_id=game, reason="Test")
    ok(good and not os.path.exists(live) and len([x for x in os.listdir(kept) if x.endswith("-mods-" + game)]) == 2, "removing keeps a backup")
    good, t = await use(b"", "console_mods")
    ok(good and game in t.split("Backups")[1] and game not in t.split("Backups")[0], "the list shows what can be restored: " + t)
    for title in ("0004001000021000", "000400000FC1D500", "../../../boot.fi"):
        good, t = await use(b"press A\n", "console_mod_install", folder="two", title_id=title, reason="Test")
        ok(not good and "can't have mods" in t.replace("isn't a game or app that can have mods", "can't have mods"), "no mods for " + title)
    good, t = await use(b"", "console_mod_install", folder="bad", title_id=game, reason="Test")
    ok(not good and "Nothing in that folder" in t, "a folder with nothing to load")
    inside = {"message/title.msbt": b"MsgStdBn" + os.urandom(3000), "message/empty.bin": b"", "stage/big.sarc": os.urandom(600000), **{"icons/%02d.bin" % i: os.urandom(i) for i in range(40)}}
    with open(T + "/game.romfs", "wb") as f:
        f.write(romfs(inside))
    good, t = await use(b"", "console_game_files", title_id=game, folder="/", deep="true")
    ok(good and "/stage/big.sarc\t600000" in t and "/message/\n" in t, "a game's files can be listed: " + t[:200])
    good, t = await use(b"", "console_game_files", title_id=game, folder="/", update="true")
    ok(not good and "C8804478" in t, "the system's own error reaches Claude: " + t)
    good, t = await use(b"press B\n", "console_game_copy", title_id=game, paths="/message", reason="Test")
    ok(not good and "said no" in t and not os.path.exists(work + "/from-console/" + game), "a refused copy leaves nothing")
    good, t = await use(b"press A\n", "console_game_copy", title_id=game, paths="/message\n/stage/big.sarc\n/icons/", reason="Test")
    ok(good and tree(work + "/from-console/" + game + "/romfs") == inside, "a game's files arrive whole: " + t)
    good, t = await use(b"press A\n", "console_game_copy", title_id=game, paths="/message/empty.bin", reason="Test")
    ok(good, "an empty file on its own: " + t)
    for p in ("/nope.bin", "/../card/3ds/ClauDS/config.txt"):
        good, t = await use(b"press A\n", "console_game_copy", title_id=game, paths=p, reason="Test")
        ok(not good, "can't copy " + p)
    good, t = await use(b"", "console_game_files", title_id="0004001000021000", folder="/")
    ok(not good, "system titles stay closed")
    ok(open(T + "/game.romfs", "rb").read() == romfs(inside), "and the game itself is unchanged")
    real, b.Bridge.fileop = b.Bridge.fileop, None

    async def stop(self, op, path, reason="", data=b""):  # the link drops halfway
        if op == "moddata" and stop.n:
            self.link.w.close()
            return False, b"dropped"
        stop.n += op == "moddata"
        return await real(self, op, path, reason, data)
    stop.n, b.Bridge.fileop = 0, stop
    good, t = await use(b"press A\n", "console_mod_install", folder="one", title_id=game, reason="Test")
    b.Bridge.fileop = real
    ok(stop.n == 1 and not good and not os.path.exists(live) and not os.path.exists(card + "/3ds/ClauDS/mods/new"), "half a mod is never put in place, or left behind")
    b.log = keep
    srv.close()
    tools.close()

asyncio.run(mods())


async def usage():
    """Claude Code's answer, through the bridge, to a console."""
    fake = T + "/fake-claude"
    with open(fake, "w") as f:
        f.write("#!%s\nimport json, sys, os\nopen(%r, 'a').write('x')\nfor l in sys.stdin:\n    d = json.loads(l)\n    if d['request']['subtype'] == 'get_usage':\n        n = int(open(%r).read())\n"
                "        print(json.dumps({'type': 'control_response', 'response': {'request_id': d['request_id'], 'response': {'rate_limits': {'limits': [{'kind': 'session', 'percent': n}]} if n else None}}}), flush=True)\n" % (sys.executable, T + "/asked", T + "/pct"))
    os.chmod(fake, 0o755)
    pct = lambda n: open(T + "/pct", "w").write(str(n))
    pct(40)
    br, sent = b.Bridge(b.Config()), []
    br.claude = fake
    br.send = lambda *a, raw=None: sent.append(a)
    t = asyncio.create_task(br.watch_usage())
    await asyncio.sleep(1.5)
    ok(not os.path.exists(T + "/asked") and not sent, "nothing is asked while no console is connected")
    br.link = object()
    await asyncio.sleep(2)
    ok(sent == [("U", "Session", "40", "")], "usage reaches the console: %r" % sent)
    chat = br.chats["u" * 16] = b.Chat({"id": "u" * 16, "title": "U", "kind": "code", "msgs": []})
    chat.running, br.usage_at = True, time.monotonic() - 50
    await asyncio.sleep(1.5)
    pct(41)
    chat.running, br.usage_at = False, time.monotonic() - 10
    await asyncio.sleep(2)
    ok(sent[-1] == ("U", "Session", "41", "") and len(sent) == 2, "and again when an answer is done: %r" % sent)
    pct(0)
    br.usage_at = 0
    await asyncio.sleep(2)
    ok(len(sent) == 2 and br.usage, "one failed look keeps the last numbers")
    t.cancel()

asyncio.run(usage())


async def deleting():
    b_home, sid = os.environ["CLAUDS_HOME"], "11111111-2222-3333-4444-555555555555"
    os.environ["CLAUDE_CONFIG_DIR"] = T + "/cc"
    os.makedirs(T + "/cc/projects/x", exist_ok=True)
    keep, log_ = T + "/cc/projects/x/99999999-2222-3333-4444-555555555555.jsonl", T + "/cc/projects/x/" + sid + ".jsonl"
    open(keep, "w").close(), open(log_, "w").close()
    br = b.Bridge(b.Config())
    img = os.path.join(br.imgs, "ab" * 8)
    open(img, "w").close()
    a = br.chats["a" * 16] = b.Chat({"id": "a" * 16, "title": "A", "kind": "home", "session": sid, "msgs": [["u", "hi"], ["i", "ab" * 8 + " 1 1 x"]]})
    z = br.chats["b" * 16] = b.Chat({"id": "b" * 16, "title": "B", "kind": "home"})
    k = br.chats["c" * 16] = b.Chat({"id": "c" * 16, "title": "C", "kind": "code"})
    for c in (a, z, k):
        br.save(c)
    f = lambda c: os.path.exists(os.path.join(br.dir, c.id + ".json"))
    for bad in ("../../x", "", "nope"):
        await br.handle("D", bad.encode())
    ok(f(a) and f(z) and f(k) and len(br.chats) == 3, "only a listed chat can be deleted")
    await br.handle("D", b"a" * 16)
    ok(not f(a) and a.id not in br.chats, "a deleted chat is gone")
    ok(not os.path.exists(img) and not os.path.exists(log_), "so are its pictures and transcript")
    ok(f(z) and f(k) and os.path.exists(keep), "everything else is left alone")
    br.add(a, "a", "late reply")
    ok(not f(a), "a late reply doesn't bring it back")
    ok(a.id not in b.Bridge(b.Config()).chats, "it stays gone after a restart")

    s2, proj = "77777777-2222-3333-4444-555555555555", T + "/myproject"
    os.makedirs(proj)
    t2 = T + "/cc/projects/x/" + s2 + ".jsonl"
    with open(t2, "w") as f_:
        f_.write('{"type":"user","cwd":"%s","message":{"content":"Build it"}}\n' % proj)
    with br.cfg.change() as d:
        d["sync"] = True
    br.sync.scan()
    l = next(x for x in br.chats.values() if x.session == s2)
    said, br.send = [], lambda t, *a, **k_: said.append((t, a))
    await br.handle("D", l.id.encode())
    ok(l.id in br.chats and os.path.exists(t2) and "In use" in said[0][1][0], "a session in use on the computer isn't deleted")
    os.utime(t2, (1, 1))
    await br.handle("D", l.id.encode())
    br.sync.scan()
    ok(l.id not in br.chats and not os.path.exists(t2) and "Build it" in open(b.HOME + "/deleted/x/" + s2 + ".jsonl").read() and os.path.isdir(proj), "a deleted session leaves the list, with a copy kept and the project untouched")
    await br.handle("D", b"c" * 16)
    ok(not f(k) and f(z) and os.path.exists(keep), "sessions started on the console can be deleted too")
    with br.cfg.change() as d:
        d["sync"] = False

asyncio.run(deleting())


def desktop():
    import json
    d = T + "/Claude"
    os.makedirs(d)
    os.environ["CLAUDS_DESKTOP"] = d
    f = d + "/claude_desktop_config.json"
    before = {"mcpServers": {"Other": {"command": "x"}}, "preferences": {"a": 1}}
    json.dump(before, open(f, "w"))
    ok(b.connect_desktop() and not b.connect_desktop(), "the connector is added once")
    now = json.load(open(f))
    ok(now["mcpServers"]["Other"] == {"command": "x"} and now["preferences"] == {"a": 1}, "other settings are left alone")
    s = now["mcpServers"]["clauds"]
    u = "https://claude.ai/chat/12345678-1234-1234-1234-123456789abc"
    chat = lambda **k: {"title": "Sent over", "chat_url": u, "messages": [{"role": "user", "text": "Hi"}, {"role": "assistant", "text": "Hello"}], **k}
    calls = [("initialize", {}), ("tools/list", {})] + [("tools/call", {"name": n, "arguments": a}) for n, a in (
        ("save_chat", chat(partial=True)), ("save_chat", chat()), ("save_chat", chat(append=True, messages=[{"role": "user", "text": "More"}])), ("save_chat", {"title": "x", "messages": []}), ("list_saved_chats", {}))]
    out = subprocess.run([s["command"], *s["args"]], input="".join(json.dumps({"jsonrpc": "2.0", "id": i, "method": m, "params": p}) + "\n" for i, (m, p) in enumerate(calls)), capture_output=True, text=True, env={**os.environ, **s["env"]}).stdout
    r = [json.loads(x)["result"] for x in out.splitlines()]
    ok("instructions" in r[0] and [t["name"] for t in r[1]["tools"]] == ["list_saved_chats", "save_chat"], "the desktop app can start it")
    ok([x["isError"] for x in r[2:]] == [False, False, False, True, False] and "Sent over" in r[6]["content"][0]["text"], "chats are saved and listed")
    br = b.Bridge(b.Config())
    c = br.chats[b.short_id("12345678-1234-1234-1234-123456789abc")]
    ok(c.kind == "home" and c.msgs == [["u", "Hi"], ["a", "Hello"], ["u", "More"]], "the same chat is updated, not copied")
    asyncio.run(br.delete(c))
    ok(not b.save_chat(chat())[0], "a chat deleted on the console stays deleted")
    ok(b.connect_desktop(False) and json.load(open(f)) == before, "disconnecting puts the settings back")
    open(f, "w").write("{broken")
    try:
        b.connect_desktop()
        ok(False, "a broken settings file is refused")
    except ValueError:
        ok(open(f).read() == "{broken", "a broken settings file is left alone")
desktop()


def updating():
    import re
    src, rsf = open(S + "/app.c").read(), open(os.path.join(R, "3ds", "app.rsf")).read()
    ok(re.search(r'#define BUILD "(\d+)"', src)[1] == re.search(r"RemasterVersion: (\d+)", rsf)[1] and re.search(r'#define VERSION "(.+?)"', src)[1] == b.VERSION, "version numbers agree everywhere")
    ok(b.cia_build(b"") == 0 and b.cia_build(os.urandom(20000)) == 0, "junk isn't an update")
updating()


def one_list():
    br, sent = b.Bridge(b.Config()), []
    br.sync.scan = lambda *a: None
    br.send = lambda t, *f, **k: sent.append((t, f))
    br.chats = {i: b.Chat({"id": i, "title": i, "kind": k, "updated": t}) for i, k, t in (("h", "home", 1), ("c", "code", 2))}
    rows = lambda: [(f[k], f[k + 4]) for t, f in sent[-1:] for k in range(0, len(f), 5)]
    asyncio.run(br.handle("L", b"code\0all"))
    ok(rows() == [("c", "0"), ("h", "0h")], "one list has everything, and marks which aren't sessions")
    asyncio.run(br.handle("L", b"code"))
    ok(rows() == [("c", "0")], "older apps still get their Code tab")
    asyncio.run(br.handle("L", b"home"))
    ok(rows() == [("h", "0")], "older apps still get their Home tab")
one_list()


def projects():
    os.environ["CLAUDS_PROJECTS"] = T + "/made"
    br, sent = b.Bridge(b.Config()), []
    br.send = lambda t, *f, **k: sent.append((t, f))
    new = lambda name: asyncio.run(br.handle("N", b"code\0" + name.encode() + b"\0new"))
    new("Snake  game")
    c = next(iter(x for x in br.chats.values() if x.project == "Snake game"))
    ok(c.kind == "code" and c.cwd == T + "/made/Snake game" and os.path.isdir(c.cwd) and b.Config().d["projects"]["Snake game"] == c.cwd and sent[0][0] == "o", "a new project gets a folder and opens")
    sent.clear()
    new("snake GAME")
    ok(sent[0][0] == "E" and len(os.listdir(T + "/made")) == 1, "the same name twice is refused")
    for bad in ("", "..", " . ", "///"):
        new(bad)
    ok(len(os.listdir(T + "/made")) == 1, "names that can't be folders are refused")
    new("../../escape")
    new("/etc/x")
    ok(sorted(os.listdir(T + "/made")) == ["Snake game", "escape", "etc x"] and not os.path.exists(T + "/escape"), "a name can't reach outside the projects folder")
    with br.cfg.change() as d:
        d["projects"] = {}
projects()


def fake_app(build):
    d = bytearray(0x2020 + 32 + 0x1E0 + 4096)  # a CIA's header and title, with nothing in it
    b.struct.pack_into("<IHHII", d, 0, 0x2020, 0, 0, 0, 0)
    o = (0x2020 + 63) & ~63
    b.struct.pack_into(">Q", d, o + 0x18C, 0x000400000FC1D500)
    b.struct.pack_into(">H", d, o + 0x1DC, build << 10)
    return bytes(d)


def updates():
    import io, shutil, zipfile
    def pack(ver, inside=None, build=40):
        f = io.BytesIO()
        with zipfile.ZipFile(f, "w") as z:
            for name, d in {"clauds_bridge.py": 'VERSION = "%s"\n' % (inside or ver), "qrcodegen.py": "new", "start-mac.command": "new", "ClauDS.cia": fake_app(build), "../evil": "x"}.items():
                z.writestr(name, d)
        return f.getvalue()
    def refused(f, *a):
        try:
            f(*a)
        except (ValueError, RuntimeError, SyntaxError):
            return True
    ok(b.version_of("v0.10.0") > b.version_of("0.9.9") > b.version_of("junk"), "versions compare by number")
    good = b.unpack_update("9.0.0", pack("9.0.0"))
    ok(sorted(good) == sorted(b.PARTS) and b.cia_build(good["ClauDS.cia"]) == 40, "only the bridge's own files are taken from an update")
    ok(refused(b.unpack_update, "9.0.0", pack("9.0.0", "8.0.0")) and refused(b.unpack_update, "9.0.0", pack("9.0.0", build=0)), "a mixed-up release is refused")
    keep = b.download, b.HERE, b.SOURCE
    b.download = lambda url, most=0: b"data"
    a = lambda url, dig: {"f": {"browser_download_url": url, "digest": dig}}
    dig = "sha256:" + hashlib.sha256(b"data").hexdigest()
    ok(b.release_file(a(b.DOWNLOADS + "v9/f", dig), "f") == b"data" and refused(b.release_file, a(b.DOWNLOADS + "v9/f", "sha256:0"), "f") and refused(b.release_file, a(b.DOWNLOADS + "v9/f", None), "f") and refused(b.release_file, a("https://example.com/f", dig), "f"), "downloads need the right place and checksum")

    import json
    job = lambda name, end="success", app="github-actions": {"name": name, "app": {"slug": app}, "status": "completed" if end else "in_progress", "conclusion": end}
    def checks(*jobs):
        b.download = lambda url, most=0: json.dumps({"check_runs": jobs}).encode()
        return b.checks_passed("9.0.0")
    ok(checks(job("app"), job("tests")) is True, "a release that passed its checks can be offered")
    ok(checks(job("app"), job("tests", "failure")) is False and checks(job("app"), job("tests"), job("app", "cancelled")) is False, "a release that failed can't")
    ok(checks() is None and checks(job("app")) is None and checks(job("app"), job("tests", None)) is None and checks(job("app"), job("tests", app="other")) is None, "nor one whose checks are missing or still going")

    async def gate():
        br, said, keep_ = b.Bridge(b.Config()), [], (b.latest_release, b.checks_passed, b.release_file, b.plan_update, b.log)
        state = [None]
        b.latest_release, b.checks_passed, b.release_file, b.plan_update = lambda: ("9.0.0", {}), lambda v: state[0], lambda *a: pack("9.0.0"), lambda v: (None, "")
        b.log = lambda *a: said.append(" ".join(map(str, a)))
        for s_ in (None, None, False, False):
            state[0] = s_
            await br.check_updates()
        held = br.update is None and not said
        state[0] = True
        await br.check_updates()
        b.latest_release, b.checks_passed, b.release_file, b.plan_update, b.log = keep_
        ok(held and br.update["version"] == "9.0.0" and "available" in said[0], "nobody hears about a release until its checks pass")
    asyncio.run(gate())

    def folder(name):
        d = T + "/" + name + "/bridge"
        os.makedirs(d)
        for n in b.PARTS:
            with open(d + "/" + n, "w") as f:
                f.write("old")
        return d
    read = lambda n: open(os.path.join(b.HERE, n), "rb").read()
    b.HERE = folder("zip")
    os.chmod(b.HERE + "/start-mac.command", 0o755)
    b.apply_update("9.0.0", good)
    ok(all(read(n) == good[n] for n in b.PARTS) and os.access(b.HERE + "/start-mac.command", os.X_OK) and open(b.HOME + "/previous-bridge/qrcodegen.py").read() == "old", "a downloaded copy is updated and the old files are kept")

    up, sh = T + "/upstream", lambda d, *a: subprocess.run(["git", "-C", d, "-c", "user.name=t", "-c", "user.email=t@example.com", "-c", "commit.gpgsign=false", *a], check=True, capture_output=True)
    folder("upstream")
    os.remove(up + "/bridge/ClauDS.cia")
    sh(up, "init", "-q")
    sh(up, "add", ".")
    sh(up, "commit", "-qm", "1")
    for d in ("clean", "dirty", "ahead"):
        sh(T, "clone", "-q", up, d)
    with open(up + "/bridge/clauds_bridge.py", "wb") as f:
        f.write(good["clauds_bridge.py"])
    sh(up, "commit", "-qam", "2")
    sh(up, "tag", "v9.0.0")
    b.SOURCE = up
    b.HERE = T + "/clean/bridge"
    b.apply_update("9.0.0", good)
    ok(read("clauds_bridge.py") == good["clauds_bridge.py"] and read("ClauDS.cia") == good["ClauDS.cia"] and b.plan_update("9.0.0") == (None, ""), "a git clone moves to the release")
    b.HERE = T + "/dirty/bridge"
    with open(b.HERE + "/qrcodegen.py", "w") as f:
        f.write("mine")
    ok(refused(b.apply_update, "9.0.0", good) and read("qrcodegen.py") == b"mine" and read("clauds_bridge.py") == b"old", "changes in a git clone are never overwritten")
    b.HERE = T + "/ahead/bridge"
    with open(b.HERE + "/qrcodegen.py", "w") as f:
        f.write("mine")
    sh(T + "/ahead", "commit", "-qam", "mine")
    ok(refused(b.apply_update, "9.0.0", good) and read("clauds_bridge.py") == b"old", "commits in a git clone are left alone")
    b.download, b.HERE, b.SOURCE = keep
updates()


def importing():
    import json, zipfile
    msg = lambda who, t: {"sender": who, "text": t, "content": [{"type": "text", "text": t}]}
    chat = lambda u, name, **k: {"uuid": u, "name": name, "updated_at": "2026-12-20T10:00:00.000Z", "chat_messages": [msg("human", "Hi"), msg("assistant", "Hello")], **k}
    def pack(name, **files):
        with zipfile.ZipFile(T + "/" + name, "w") as z:
            for f, d in files.items():
                z.writestr(f.replace("__", "/") + ".json", json.dumps(d))
        return T + "/" + name
    a = pack("data-1.zip", conversations=[chat("u1", "Plain"), chat("u2", "In project", project={"uuid": "p1", "name": "Trip"})], users=[{}])
    z = pack("data-2.zip", projects__p1={"uuid": "p1", "name": "Trip", "prompt_template": "Be brief", "docs": []}, projects__p2={"uuid": "p2", "name": "Trip"}, projects__p3={"uuid": "p3", "name": "Demo", "is_starter_project": True})
    ok(b.is_export(a) and b.is_export(z) and not b.is_export(pack("holiday.zip", photo={})), "an export is recognised, other zips aren't")
    ok(b.import_export(a, z) == (2, 2) and sorted(b.home_projects()) == ["Trip", "Trip (2)"], "chats and projects come in from separate files")
    br = b.Bridge(b.Config())
    c = {c.title: c for c in br.chats.values()}
    ok(c["In project"].project == "Trip" and c["Plain"].project == "" and c["Plain"].kind == "home", "chats stay with their project")
    ok("Be brief" in br.about_project("Trip") and br.about_project("nope") == "", "Claude is given the project's instructions")
    asyncio.run(br.delete(c["Plain"]))
    ok(b.import_export(z, a) == (1, 2) and sorted(b.home_projects()) == ["Trip", "Trip (2)"], "importing again adds no copies and doesn't bring back deleted chats")

    home, os.environ["HOME"] = os.environ.get("HOME", ""), T + "/user"  # the current layout: a file for each kind, saved one at a time
    dl = T + "/user/Downloads"
    os.makedirs(dl + "/conversations-000")
    with open(dl + "/manifest.json", "w") as f:
        json.dump({"created_at": "2026-12-29T10:00:00Z", "data_files": [{"filename": "conversations-000.zip", "export_url": "https://claude.ai/export/x/download/1"}]}, f)
    with open(dl + "/conversations-000/conversations.json", "w") as f:
        json.dump([chat("u9", "Split", project={"uuid": "p9", "name": "Later"})], f)
    os.utime(dl + "/conversations-000", (1, 1))
    pack("user/Downloads/holiday.zip", projects={})
    cfg = b.Config()
    first = b.new_exports(cfg)
    ok(b.export_links() == [dl + "/manifest.json"] and [p for _, p in first] == [dl + "/conversations-000"], "a manifest and an unzipped folder with an old date are found")
    b.import_export(first[0][1])
    cfg.d["last_import"] = first[0][0]
    time.sleep(.05)
    pack("user/Downloads/projects-000.zip", projects={"uuid": "p9", "name": "Later", "prompt_template": "Be kind"})
    later = b.new_exports(cfg)
    ok([os.path.basename(p) for _, p in later] == ["projects-000.zip"], "a projects file that comes later is found")
    b.import_export(later[0][1])
    br2 = b.Bridge(b.Config())
    ok([c.project for c in br2.chats.values() if c.title == "Split"] == ["Later"] and "Be kind" in br2.about_project("Later"), "and its chats are in that project")
    os.environ["HOME"] = home

    os.makedirs(T + "/code/app"), os.makedirs(T + "/code/other")
    import tempfile
    tempfile.tempdir = T + "/nowhere"  # the test folder itself is temporary, which would hide everything
    with open(T + "/cc/.claude.json", "w") as f:
        json.dump({"projects": {T + "/code/app": {"hasTrustDialogAccepted": True}, T + "/code/other": {}, T + "/gone": {"hasTrustDialogAccepted": True}, os.path.expanduser("~"): {"hasTrustDialogAccepted": True}}}, f)
    ok("app" not in br.projects(), "projects stay hidden until sync is on")
    with br.cfg.change() as d:
        d["sync"] = True
    ok([p for p in br.projects() if p in ("app", "other", "gone")] == ["app"] and os.path.realpath(os.path.expanduser("~")) not in br.projects().values(), "then trusted ones show, but never the home folder")

importing()


def speech():
    import array, math
    tone = lambda amp, n: array.array("h", (int(amp * math.sin(i / 4)) for i in range(n)))
    rms = lambda a: math.sqrt(sum(v * v for v in a) / len(a))
    quiet = tone(1500, 8000) + array.array("h", bytes(3200)) + tone(6000, 8000)
    out = b.louder(quiet)
    ok(len(out) == len(quiet) and rms(out) > 2 * rms(quiet) and max(map(abs, out)) <= 32000, "speech is made louder without clipping")
    ok(not any(b.louder(array.array("h", bytes(4000)))) and len(b.louder(array.array("h"))) == 0, "silence stays silent")

speech()
print("All %d checks passed." % n)
