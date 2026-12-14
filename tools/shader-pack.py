#!/usr/bin/env python3
"""Shader lists: one player's pipeline cache (the emulator's cache folder of the game) in one file,
which the launcher bundles and the emulator merges into the player's own cache.

  python tools/shader-pack.py build <cache folder> --revision <emulator revision> [--out <folder>] [--no-code]
  python tools/shader-pack.py unpack <pack> <folder>
  python tools/shader-pack.py selftest

build writes <id>.fzhpack and <id>.json (id, revision, format, profile, pipelines, size, sha256).
A pack is one zlib stream; inside: the magic b"FZHSP1\\n", then per file a u16 LE name length,
the name, a u32 LE data size and the data, then a u16 LE 0. profile.bin comes first, the other
files follow sorted by name. The id is the first 16 hex digits of the pack's SHA-256.

With --no-code the pack holds no shader code: no .spv, and an empty profile.bin. The emulator
rebuilds every shader from the player's own game files with the player's GPU profile, so such a
pack fits any GPU; its profile field is ANY_PROFILE. This is the list the launcher ships
(docs/releasing.md).
"""
import argparse, hashlib, json, os, re, struct, sys, tempfile, time, zlib

MAGIC = b"FZHSP1\n"
PROFILE = "profile.bin"
NAME = re.compile(r"^[0-9A-Za-z_]+\.(key|meta|spv|bin)$")
MAX_NAME = 64
MAX_ENTRY = 64 << 20
MAX_PACK = 256 << 20
ANY_PROFILE = "0" * 64


class PackError(Exception):
    pass


def cache_files(folder, no_code=False):
    """The cache's file names, profile.bin first; anything else in the folder is an error."""
    names = sorted(os.listdir(folder))
    wrong = [n for n in names if not NAME.match(n) or len(n) > MAX_NAME or not os.path.isfile(os.path.join(folder, n))]
    if wrong:
        raise PackError("not a cache file: %s" % ", ".join(wrong[:5]))
    if PROFILE not in names and not no_code:
        raise PackError("%s is missing" % PROFILE)
    if not any(n.endswith(".key") for n in names):
        raise PackError("no .key file")
    return [PROFILE] + [n for n in names if n != PROFILE and not (no_code and n.endswith(".spv"))]


def cache_format(folder, names):
    """"<binary>.<meta>.<key>" from the headers of the .meta and .key files, which must agree."""
    seen = {}
    for name in names:
        if not name.endswith((".meta", ".key")):
            continue
        with open(os.path.join(folder, name), "rb") as f:
            head = f.read(8)
        if name.endswith(".meta"):
            if len(head) < 8:
                raise PackError("%s is too short" % name)
            meta, binary = struct.unpack("<II", head)
            seen.setdefault(("meta", meta), name)
            seen.setdefault(("binary", binary), name)
        else:
            if len(head) < 4:
                raise PackError("%s is too short" % name)
            seen.setdefault(("key", struct.unpack("<I", head[:4])[0]), name)
    versions = {}
    for (kind, value), name in seen.items():
        if kind in versions:
            raise PackError("the files disagree on the %s version: %d (%s) and %d (%s)" % (kind, versions[kind][0], versions[kind][1], value, name))
        versions[kind] = (value, name)
    if "binary" not in versions:
        raise PackError("no .meta file")
    return "%d.%d.%d" % (versions["binary"][0], versions["meta"][0], versions["key"][0])


def entry_header(name, size):
    raw = name.encode("ascii")
    if not 1 <= len(raw) <= MAX_NAME or not NAME.match(name):
        raise PackError("bad name %r" % name)
    if size > MAX_ENTRY:
        raise PackError("%s is larger than %d bytes" % (name, MAX_ENTRY))
    return struct.pack("<H", len(raw)) + raw + struct.pack("<I", size)


def write_pack(entries, out):
    """Writes (name, bytes) entries to the binary file `out`; returns (size, sha256 hex)."""
    digest = hashlib.sha256()
    size = 0
    z = zlib.compressobj(9)

    def put(data):
        nonlocal size
        if data:
            out.write(data)
            digest.update(data)
            size += len(data)

    put(z.compress(MAGIC))
    for name, data in entries:
        put(z.compress(entry_header(name, len(data))))
        put(z.compress(data))
    put(z.compress(struct.pack("<H", 0)))
    put(z.flush())
    return size, digest.hexdigest()


class _Inflater:
    """Reads exact byte counts from a zlib stream without inflating more than asked."""

    def __init__(self, f):
        self.f = f
        self.z = zlib.decompressobj()
        self.pending = b""

    def read(self, n):
        parts, want = [], n
        while want:
            if self.pending:
                piece = self.z.decompress(self.pending, want)
                self.pending = self.z.unconsumed_tail
            elif self.z.eof:
                break
            else:
                raw = self.f.read(65536)
                if not raw:
                    piece = self.z.flush(want)
                    if not piece:
                        break
                else:
                    self.pending = raw
                    continue
            parts.append(piece)
            want -= len(piece)
        data = b"".join(parts)
        if len(data) != n:
            raise PackError("the pack ends too early")
        return data

    def finish(self):
        """The stream must end here, with nothing after it."""
        if self.pending:
            if self.z.decompress(self.pending, 1):
                raise PackError("data after the end marker")
            self.pending = self.z.unconsumed_tail
        while not self.z.eof:
            raw = self.f.read(65536)
            if not raw:
                raise PackError("the zlib stream is not complete")
            if self.z.decompress(raw, 1):
                raise PackError("data after the end marker")
            self.pending = self.z.unconsumed_tail
            if self.pending:
                raise PackError("data after the end marker")
        if self.z.unused_data or self.pending or self.f.read(1):
            raise PackError("bytes after the zlib stream")


def read_pack(f):
    """Yields the (name, bytes) entries of the pack in the binary file `f`, checking everything."""
    inf = _Inflater(f)
    try:
        if inf.read(len(MAGIC)) != MAGIC:
            raise PackError("not a shader pack")
        seen = set()
        while True:
            (length,) = struct.unpack("<H", inf.read(2))
            if length == 0:
                break
            if length > MAX_NAME:
                raise PackError("name of %d bytes" % length)
            raw = inf.read(length)
            name = raw.decode("ascii", "replace")
            if not NAME.match(name) or not raw.isascii():
                raise PackError("bad name %r" % raw)
            if name in seen:
                raise PackError("%s twice" % name)
            if not seen and name != PROFILE:
                raise PackError("%s is not first" % PROFILE)
            seen.add(name)
            (size,) = struct.unpack("<I", inf.read(4))
            if size > MAX_ENTRY:
                raise PackError("%s: %d bytes" % (name, size))
            yield name, inf.read(size)
        if PROFILE not in seen:
            raise PackError("%s is missing" % PROFILE)
        inf.finish()
    except zlib.error as e:
        raise PackError("bad zlib data: %s" % e)


def build(folder, revision, out_dir, no_code=False):
    if not re.match(r"^[0-9A-Za-z._-]{1,64}$", revision):
        raise PackError("bad revision %r" % revision)
    names = cache_files(folder, no_code)
    fmt = cache_format(folder, names)
    if no_code:
        profile = ANY_PROFILE
    else:
        with open(os.path.join(folder, PROFILE), "rb") as f:
            profile = hashlib.sha256(f.read()).hexdigest()

    def entries():
        for name in names:
            if no_code and name == PROFILE:
                yield name, b""
                continue
            with open(os.path.join(folder, name), "rb") as f:
                yield name, f.read()

    os.makedirs(out_dir, exist_ok=True)
    fd, temp = tempfile.mkstemp(suffix=".part", dir=out_dir)
    try:
        with os.fdopen(fd, "wb") as out:
            size, sha256 = write_pack(entries(), out)
        if size > MAX_PACK:
            raise PackError("the pack has %d bytes, more than %d" % (size, MAX_PACK))
        pack_id = sha256[:16]
        path = os.path.join(out_dir, pack_id + ".fzhpack")
        os.replace(temp, path)
    except BaseException:
        if os.path.exists(temp):
            os.remove(temp)
        raise
    info = {
        "id": pack_id,
        "revision": revision,
        "format": fmt,
        "profile": profile,
        "pipelines": sum(n.endswith(".key") for n in names),
        "size": size,
        "sha256": sha256,
    }
    with open(os.path.join(out_dir, pack_id + ".json"), "w", encoding="utf-8") as f:
        json.dump(info, f, indent=2)
        f.write("\n")
    return path, info, len(names)


def unpack(pack, folder):
    if os.path.isdir(folder) and os.listdir(folder):
        raise PackError("%s is not empty" % folder)
    os.makedirs(folder, exist_ok=True)
    count = 0
    with open(pack, "rb") as f:
        for name, data in read_pack(f):
            with open(os.path.join(folder, name), "xb") as out:
                out.write(data)
            count += 1
    return count


def same_folders(a, b):
    names = sorted(os.listdir(a))
    if names != sorted(os.listdir(b)):
        return False
    for n in names:
        with open(os.path.join(a, n), "rb") as x, open(os.path.join(b, n), "rb") as y:
            if x.read() != y.read():
                return False
    return True


def selftest():
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "cache")
        os.makedirs(src)
        files = {
            "profile.bin": os.urandom(300),
            "0x0000000000000001.key": struct.pack("<II", 4, 1) + os.urandom(40),
            "0x0000000000000002.key": struct.pack("<II", 4, 1) + os.urandom(70000),
            "0x0000000000000001.meta": struct.pack("<II", 7, 7) + os.urandom(100),
            "0x0000000000000001_0.spv": os.urandom(5000),
            "0x0000000000000001_1.spv": b"",
        }
        for n, data in files.items():
            with open(os.path.join(src, n), "wb") as f:
                f.write(data)
        path, info, count = build(src, "selftest", os.path.join(tmp, "out"))
        assert count == len(files)
        assert info["format"] == "7.7.4" and info["pipelines"] == 2, info
        assert info["profile"] == hashlib.sha256(files["profile.bin"]).hexdigest()
        assert info["id"] == info["sha256"][:16] == os.path.basename(path)[:16]
        with open(path, "rb") as f:
            raw = f.read()
        assert len(raw) == info["size"] and hashlib.sha256(raw).hexdigest() == info["sha256"]
        plain = zlib.decompress(raw)
        assert plain.startswith(MAGIC + struct.pack("<H", 11) + b"profile.bin")
        assert plain.endswith(b"\0\0")
        assert unpack(path, os.path.join(tmp, "back")) == len(files)
        assert same_folders(src, os.path.join(tmp, "back"))
        assert build(src, "selftest", os.path.join(tmp, "again"))[1]["sha256"] == info["sha256"]

        def refused(data, why):
            try:
                for _ in read_pack(_bytes(data)):
                    pass
            except PackError:
                return
            raise AssertionError("accepted: " + why)

        refused(raw + b"x", "bytes after the stream")
        refused(raw[:-1], "a cut stream")
        refused(zlib.compress(plain + b"x"), "data after the end marker")
        refused(zlib.compress(plain[:-2]), "no end marker")
        refused(zlib.compress(b"FZHSP2\n" + plain[7:]), "another magic")
        bad_name = MAGIC + struct.pack("<H", 11) + b"../evil.bin" + struct.pack("<I", 0) + b"\0\0"
        refused(zlib.compress(bad_name), "a path in a name")
        overlong = MAGIC + struct.pack("<H", 11) + b"profile.bin" + struct.pack("<I", 1000) + b"abc\0\0"
        refused(zlib.compress(overlong), "data longer than the pack")
        not_first = MAGIC + struct.pack("<H", 5) + b"a.key" + struct.pack("<I", 0) + b"\0\0"
        refused(zlib.compress(not_first), "profile.bin not first")

        path, info, count = build(src, "selftest", os.path.join(tmp, "nocode"), no_code=True)
        assert count == len(files) - 2 and info["profile"] == ANY_PROFILE, info
        assert info["format"] == "7.7.4" and info["pipelines"] == 2, info
        back = os.path.join(tmp, "nocode-back")
        assert unpack(path, back) == count
        assert sorted(os.listdir(back)) == sorted(n for n in files if not n.endswith(".spv"))
        assert os.path.getsize(os.path.join(back, PROFILE)) == 0
        os.remove(os.path.join(src, PROFILE))
        assert build(src, "selftest", os.path.join(tmp, "nocode2"), no_code=True)[1]["sha256"] == info["sha256"]
        try:
            build(src, "selftest", os.path.join(tmp, "noprofile"))
            raise AssertionError("accepted a cache without profile.bin")
        except PackError:
            pass
        with open(os.path.join(src, PROFILE), "wb") as f:
            f.write(files[PROFILE])

        with open(os.path.join(src, "0x0000000000000003.key"), "wb") as f:
            f.write(struct.pack("<I", 5))
        try:
            build(src, "selftest", os.path.join(tmp, "mixed"))
            raise AssertionError("accepted two key versions")
        except PackError:
            pass
    print("selftest passed")


class _bytes:
    def __init__(self, data):
        self.data, self.at = data, 0

    def read(self, n=-1):
        n = len(self.data) - self.at if n < 0 else n
        out = self.data[self.at:self.at + n]
        self.at += len(out)
        return out


def main(argv):
    parser = argparse.ArgumentParser(description="Builds and checks shader lists.")
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("build")
    p.add_argument("cache")
    p.add_argument("--revision", required=True)
    p.add_argument("--out", default=".")
    p.add_argument("--no-code", action="store_true", help="leave the shader code out (see above)")
    p = sub.add_parser("unpack")
    p.add_argument("pack")
    p.add_argument("folder")
    sub.add_parser("selftest")
    args = parser.parse_args(argv)
    try:
        if args.command == "build":
            started = time.monotonic()
            path, info, count = build(args.cache, args.revision, args.out, args.no_code)
            print("%s: %d files, %d pipelines, format %s, profile %s" % (path, count, info["pipelines"], info["format"], info["profile"][:16]))
            print("  %d bytes, sha256 %s, %.1f s" % (info["size"], info["sha256"], time.monotonic() - started))
        elif args.command == "unpack":
            print("%d files written to %s" % (unpack(args.pack, args.folder), args.folder))
        else:
            selftest()
    except (PackError, OSError) as e:
        print("error: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
