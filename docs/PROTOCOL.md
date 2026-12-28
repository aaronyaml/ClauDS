# ClauDS link protocol

One TCP connection, port 4747 by default. Integers are big-endian. `||` joins bytes. `H` is SHA-256 and `M(k, x)` is HMAC-SHA256.

## Pairing by QR code

While pairing is open, the bridge shows `CLAUDS:<S>:<host>:<port>`, where `S` is 16 random bytes in upper-case hex. The console's permanent key is `H("qr" || S)`, taking `S` as text. The console then opens an ordinary session with it. The first session to succeed registers the key and closes pairing. The code travels by light, not over the network, so there's nothing for the person to compare.

## Pairing by comparing a code

The bridge accepts this only while pairing is open (3 minutes after you type `p`), one attempt at a time.

1. Console → bridge: `"CDP1" || H("commit" || Pc || Nc)`, where `Pc` is a fresh X25519 public key and `Nc` is 16 random bytes.
2. Bridge → console: `Pb || Nb`.
3. Console → bridge: `Pc || Nc`. The bridge checks it against the commitment.
4. Both show the first four bytes of `H("code" || T)` modulo 1,000,000, with `T = Pc || Nc || Pb || Nb`. The person checks that they match and says so on both sides.
5. With `Z = M(X25519 shared secret, "pair" || T)`, the console sends `M(Z, "console ok")` and the bridge answers `M(Z, "bridge ok")`.
6. The console's permanent key is `M(Z, "device key")`.

The commitment is what makes six digits enough: someone in the middle has to choose their keys before seeing the other side's, so they get one guess in a million per attempt.

## Session

1. Console → bridge: `"CDS1" || Nc || H("id" || K)[0:8]`
2. Bridge → console: `Nb || M(K, "srv" || Nc || Nb)`
3. Console → bridge: `M(K, "cli" || Nc || Nb)`

Keys are `M(K, "c2s" || Nc || Nb)` and `M(K, "s2c" || Nc || Nb)`. Each splits into an encryption key `M(k, "enc")` and a tag key `M(k, "mac")`.

A frame is `length(4) || ciphertext || tag(16)`. The keystream is `M(enc, seq(8) || block(4))` for each 32-byte block, and the tag is the first 16 bytes of `M(mac, seq(8) || length(4) || ciphertext)`. `seq` counts frames from 0 in each direction, so a frame that is replayed, dropped or changed ends the connection. The plaintext is one type byte and then NUL-separated UTF-8 fields.

**Not provided:** forward secrecy. Someone who records traffic and later steals a console's key could read the recording.

## Discovery

While no console is connected, the bridge broadcasts `"CDSB" || port(2) || pairing(1) || computer name` to UDP 4748 every two seconds. It's only a hint about where to connect, and proves nothing.
