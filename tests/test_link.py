#!/usr/bin/env python3
"""Checks the security-critical parts: the C and Python crypto agree, bad peers are refused, and the SD card guard holds.
Run with: python tests/test_link.py   (needs gcc)"""
import asyncio, ctypes, hashlib, os, subprocess, sys, tempfile, time
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
T = tempfile.mkdtemp()
os.environ["CLAUDS_HOME"] = os.path.join(T, "home")
os.environ.pop("CLAUDS_KEY", None)
os.environ["CLAUDS_FAKE_STT"] = "hi"
sys.path.insert(0, os.path.join(R, "bridge"))
import clauds_bridge as b

with open(os.path.join(T, "stub.c"), "w") as f:
    f.write('#include "plat.h"\nconst char *plat_sd = "%s/sd";\nuint32_t plat_ms(void) { static uint32_t n; return ++n; }\n' % T)
S = os.path.join(R, "3ds", "source")
subprocess.check_call(["gcc", "-shared", "-fPIC", "-O1", "-std=gnu11", "-I" + S, S + "/crypto.c", S + "/sdcard.c", T + "/stub.c", "-o", T + "/lib.so"])
c = ctypes.CDLL(T + "/lib.so")
n = 0


def ok(cond, what):
    global n
    n += 1
    if not cond:
        sys.exit("FAILED: " + what)


def buf(x):
    return (ctypes.c_uint8 * len(x)).from_buffer_copy(x)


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
for p in ("/3ds/Demo/Demo.3dsx", "/3DS/x.txt", "/Themes/a/b.bin", "/splashes/top.bin"):
    ok(c.sd_can_write(p.encode()), "should allow " + p)
for p in ("/boot.firm", "/boot.3dsx", "/luma/config.ini", "/LUMA/x", "/Nintendo 3DS/a", "/gm9/x", "/3ds/../boot.firm", "/3ds/./x", "/3ds//x", "/3ds/", "/3ds", "/3ds/ClauDS/config.txt", "/3ds/clauds/ClauDS.3dsx",
          "/3ds/ClauDS", "/3ds/CLAUDS~1/config.txt", "/3ds/ClauDS./config.txt", "/3ds/ClauDS /config.txt", "3ds/x", "", "/3ds/a:b", "/3ds/a\\..\\..\\boot.firm", "/3ds/x\n", "/3dsx/y", "sdmc:/3ds/x", "/3ds/" + "a" * 300):
    ok(not c.sd_can_write(p.encode()), "should refuse writing " + repr(p[:40]))
for p in ("/3ds/ClauDS/config.txt", "/3DS/CLAUDS/CONFIG.TXT", "/3ds/ClauDS/./config.txt", "/3ds/CLAUDS~1/CONFIG.TXT", "/3ds//ClauDS/config.txt"):
    ok(not c.sd_can_read(p.encode()), "should refuse reading " + p)
c.sd_write.restype = c.sd_delete.restype = ctypes.c_char_p
c.sd_write.argtypes, c.sd_delete.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t], [ctypes.c_char_p]
os.makedirs(T + "/sd")
ok(c.sd_write(b"/3ds/A/f.txt", b"one", 3) is None and c.sd_write(b"/3ds/A/f.txt", b"two", 3) is None, "write twice")
ok(open(T + "/sd/3ds/A/f.txt").read() == "two", "new contents")
ok(c.sd_delete(b"/3ds/A/f.txt") is None and not os.path.exists(T + "/sd/3ds/A/f.txt"), "delete")
ok(sorted(open(os.path.join(T, "sd/3ds/ClauDS/backup", f)).read() for f in os.listdir(T + "/sd/3ds/ClauDS/backup")) == ["one", "two"], "backups of both versions")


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
        except asyncio.IncompleteReadError:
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
        except asyncio.IncompleteReadError:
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
    for bad in ("c" * 16, "../../x", "", "nope"):
        await br.handle("D", bad.encode())
    ok(f(a) and f(z) and f(k) and len(br.chats) == 3, "only Home chats can be deleted")
    await br.handle("D", b"a" * 16)
    ok(not f(a) and a.id not in br.chats, "a deleted chat is gone")
    ok(not os.path.exists(img) and not os.path.exists(log_), "so are its pictures and transcript")
    ok(f(z) and f(k) and os.path.exists(keep), "everything else is left alone")
    br.add(a, "a", "late reply")
    ok(not f(a), "a late reply doesn't bring it back")
    ok(a.id not in b.Bridge(b.Config()).chats, "it stays gone after a restart")

asyncio.run(deleting())
print("All %d checks passed." % n)
