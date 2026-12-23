"""Encryption for the fake server, straight from libcrypto and libsodium."""
import ctypes, ctypes.util, functools, os, struct, threading

_c = ctypes.CDLL(ctypes.util.find_library("crypto"))
_s = ctypes.CDLL(ctypes.util.find_library("sodium"))
_s.sodium_init()
P, I, S = ctypes.c_void_p, ctypes.c_int, ctypes.c_size_t
for name, res, args in [
    ("EVP_CIPHER_CTX_new", P, []), ("EVP_aes_256_gcm", P, []),
    ("EVP_EncryptInit_ex", I, [P, P, P, P, P]), ("EVP_DecryptInit_ex", I, [P, P, P, P, P]),
    ("EVP_EncryptUpdate", I, [P, P, P, P, I]), ("EVP_DecryptUpdate", I, [P, P, P, P, I]),
    ("EVP_EncryptFinal_ex", I, [P, P, P]), ("EVP_DecryptFinal_ex", I, [P, P, P]),
    ("EVP_CIPHER_CTX_ctrl", I, [P, I, I, P]), ("EVP_PKEY_Q_keygen", P, None),
    ("EVP_PKEY_get_octet_string_param", I, [P, ctypes.c_char_p, P, S, P]),
    ("EVP_MD_CTX_new", P, []), ("EVP_sha256", P, []), ("EVP_MD_CTX_free", None, [P]),
    ("EVP_DigestSignInit", I, [P, P, P, P, P]), ("EVP_DigestSign", I, [P, P, P, P, S]),
]:
    f = getattr(_c, name)
    f.restype = res
    if args is not None:
        f.argtypes = args
_ctx = _c.EVP_CIPHER_CTX_new()
_lock = threading.Lock()
_aes = _c.EVP_aes_256_gcm()

def alone(f):
    """Several servers run at once, each with threads, and all share the one context."""
    @functools.wraps(f)
    def g(*args):
        with _lock:
            return f(*args)
    return g


class Cipher:
    """The two rtpsize modes; the nonce is the packet's last four bytes."""
    def __init__(self, mode, key):
        self.aes, self.key, self.n = "aes256_gcm" in mode, key, 0

    @alone
    def seal(self, clear, body):
        self.n += 1
        tail = struct.pack(">I", self.n)
        if self.aes:
            out, n, tag = ctypes.create_string_buffer(len(body) + 16), I(), ctypes.create_string_buffer(16)
            _c.EVP_EncryptInit_ex(_ctx, _aes, None, self.key, tail + bytes(8))
            _c.EVP_EncryptUpdate(_ctx, None, ctypes.byref(n), clear, len(clear))
            _c.EVP_EncryptUpdate(_ctx, out, ctypes.byref(n), body, len(body))
            _c.EVP_EncryptFinal_ex(_ctx, tag, ctypes.byref(n))
            _c.EVP_CIPHER_CTX_ctrl(_ctx, 16, 16, tag)
            return clear + out.raw[:len(body)] + tag.raw + tail
        out, n = ctypes.create_string_buffer(len(body) + 16), ctypes.c_ulonglong()
        _s.crypto_aead_xchacha20poly1305_ietf_encrypt(out, ctypes.byref(n), body, ctypes.c_ulonglong(len(body)), clear,
                                                       ctypes.c_ulonglong(len(clear)), None, tail + bytes(20), self.key)
        return clear + out.raw + tail

    @alone
    def open(self, p, clear):
        if len(p) < clear + 20:
            return None
        head, body, tail = p[:clear], p[clear:-4], p[-4:]
        if self.aes:
            text, tag = body[:-16], body[-16:]
            out, n = ctypes.create_string_buffer(len(text) + 16), I()
            _c.EVP_DecryptInit_ex(_ctx, _aes, None, self.key, tail + bytes(8))
            _c.EVP_DecryptUpdate(_ctx, None, ctypes.byref(n), head, len(head))
            _c.EVP_DecryptUpdate(_ctx, out, ctypes.byref(n), text, len(text))
            _c.EVP_CIPHER_CTX_ctrl(_ctx, 17, 16, tag)
            return out.raw[:len(text)] if _c.EVP_DecryptFinal_ex(_ctx, out, ctypes.byref(n)) == 1 else None
        out, n = ctypes.create_string_buffer(len(body)), ctypes.c_ulonglong()
        r = _s.crypto_aead_xchacha20poly1305_ietf_decrypt(out, ctypes.byref(n), None, body, ctypes.c_ulonglong(len(body)), head,
                                                           ctypes.c_ulonglong(len(head)), tail + bytes(20), self.key)
        return out.raw[:len(body) - 16] if r == 0 else None

class SigningKey:
    """ECDSA on P-256 with SHA-256, as the MLS suite of the calls has it."""
    def __init__(self):
        self.k = _c.EVP_PKEY_Q_keygen(None, None, b"EC", b"P-256")
        b, n = ctypes.create_string_buffer(200), S()
        assert _c.EVP_PKEY_get_octet_string_param(self.k, b"pub", b, 200, ctypes.byref(n)) == 1
        self.public = b.raw[:n.value]
        assert len(self.public) == 65 and self.public[0] == 4

    def sign(self, data):
        c = _c.EVP_MD_CTX_new()
        out, n = ctypes.create_string_buffer(200), S(200)
        assert _c.EVP_DigestSignInit(c, None, _c.EVP_sha256(), None, self.k) == 1
        assert _c.EVP_DigestSign(c, out, ctypes.byref(n), data, len(data)) == 1
        _c.EVP_MD_CTX_free(c)
        return out.raw[:n.value]
