"""The voice server's part in the calls' MLS groups (RFC 9420): the external sender, which proposes
who is added and removed. libdave on the other end checks every byte of it."""
import hashlib, struct
from crypt import SigningKey

def vec(b):
    n = len(b)
    if n < 64: return bytes([n]) + b
    if n < 16384: return struct.pack(">H", 0x4000 | n) + b
    return struct.pack(">I", 0x80000000 | n) + b

class Reader:
    def __init__(self, b): self.b, self.at = b, 0
    def take(self, n):
        if self.at + n > len(self.b): raise ValueError("short message")
        self.at += n
        return self.b[self.at - n:self.at]
    def int(self, n): return int.from_bytes(self.take(n), "big")
    def vec(self):
        k = self.b[self.at] >> 6
        return self.take(self.int(1 << k) & ((1 << (8 * (1 << k) - 2)) - 1))

class ExternalSender:
    def __init__(self, group):
        self.group, self.key = struct.pack(">Q", group), SigningKey()
        self.package = vec(self.key.public) + struct.pack(">H", 1) + vec(b"\0\1\1\0")

    def _message(self, epoch, proposal):
        # FramedContent of an external sender (type 2, number 0) holding a proposal (type 2)
        content = vec(self.group) + struct.pack(">Q", epoch) + b"\2" + bytes(4) + vec(b"") + b"\2" + proposal
        signed = struct.pack(">HH", 1, 1) + content
        sig = self.key.sign(vec(b"MLS 1.0 FramedContentTBS") + vec(signed))
        return signed + vec(sig), struct.pack(">H", 1) + content + vec(sig)

    def propose(self, epoch, changes):
        """`changes`: ("add", key package) or ("remove", leaf). Gives the message and its references."""
        out, refs = b"", []
        for kind, what in changes:
            m, auth = self._message(epoch, struct.pack(">H", 1) + what if kind == "add" else struct.pack(">HI", 3, what))
            out += m
            refs.append(hashlib.sha256(vec(b"MLS 1.0 Proposal Reference") + vec(auth)).digest())
        return b"\0" + vec(out), refs

    @staticmethod
    def revoke(refs):
        return b"\1" + vec(b"".join(vec(r) for r in refs))

def split_commit(b):
    """Of a commit with a welcome behind it: epoch, sender's leaf, commit, welcome."""
    r = Reader(b)
    if r.int(2) != 1 or r.int(2) != 1: raise ValueError("no public message")
    r.vec()
    epoch = r.int(8)
    if r.int(1) != 1: raise ValueError("not from a member")
    leaf = r.int(4)
    r.vec()
    if r.int(1) != 3: raise ValueError("no commit")
    r.vec()                      # the proposals
    if r.int(1):                 # a path: leaf node, then the nodes above
        r.vec(); r.vec()
        r.int(2); r.vec()
        for _ in range(5): r.vec()
        if r.int(1) != 3: raise ValueError("odd leaf")
        r.vec(); r.vec(); r.vec()
        r.vec()
    r.vec(); r.vec()             # signature, confirmation tag
    r.vec()                      # membership tag
    return epoch, leaf, b[:r.at], b[r.at:]
