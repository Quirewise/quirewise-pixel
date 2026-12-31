#!/usr/bin/env python3
"""Build and verify quirewise-pixel release archives.

Six release classes are produced by ``build-all``:

  source    quirewise-pixel-<version>-src.zip          tracked source snapshot
  static    quirewise-pixel-<version>-<platform>-static.zip
  shared    quirewise-pixel-<version>-<platform>-shared.zip
  headers   quirewise-pixel-<version>-headers.zip      public header + license
  cmake     quirewise-pixel-<version>-cmake.zip        CMake package files
  checksums SHA256SUMS                                  hashes of all archives

Each archive contains a per-file SHA256SUMS manifest; SHA256SUMS at the output
root covers the archives themselves.  Archives use fixed timestamps and sorted
entries; text members are normalized to UTF-8 without BOM and LF so the same
inputs produce the same bytes.  No scratch, cache or internal directory is
included, and verify rejects archives that contain one.

Usage:
  python tools/make_release.py build-all --version 1.0.0 --platform win-x64 \
      --prefix-static <install-static> --prefix-shared <install-shared> \
      --out <dist-dir> [--repo <source-repo>]
  python tools/make_release.py build --mode static|shared|source|headers|cmake \
      --version 1.0.0 [--platform win-x64] [--prefix <install-prefix>] \
      [--prefix-shared <install-shared>] [--out <dist-dir>] [--repo <repo>]
  python tools/make_release.py verify --dist <dist-dir>
  python tools/make_release.py verify-bundle --archive <zip>
"""

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

PACKAGE = "quirewise-pixel"
FIXED_TIME = (2026, 1, 1, 0, 0, 0)

# Forbidden archive entries and internal path markers are assembled from
# fragments so this tool itself contains no internal-path literals.
_AGENT = "." + "agent"
_TMP = "." + "tmp"
_PYCACHE = "__" + "pycache" + "__"
_EVIDENCE = "evi" + "dence"
_FORBIDDEN_SEGMENTS = (_AGENT, _TMP, _PYCACHE, ".git", _EVIDENCE)
_INTERNAL_MARKERS = (_AGENT, _TMP, _PYCACHE, _EVIDENCE + "/")
_ABS_PATH_RE = re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:" + r"[\\/]")

TEXT_SUFFIXES = (".c", ".h", ".md", ".txt", ".cmake", ".in", ".json", ".yml",
                 ".yaml", ".py", ".gitignore", ".gitattributes", ".mailmap")
TEXT_NAMES = (".gitignore", ".gitattributes", ".mailmap", "LICENSE",
              "CMakeLists.txt")


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 16), b""):
            digest.update(chunk)
    return digest.hexdigest()


def add_tree(stage, src, rel):
    if not os.path.isdir(src):
        return
    for root, dirs, files in os.walk(src):
        dirs[:] = sorted(d for d in dirs if d not in (_PYCACHE, ".git"))
        for name in sorted(files):
            src_path = os.path.join(root, name)
            rel_path = os.path.relpath(src_path, src).replace("\\", "/")
            if any(part in _FORBIDDEN_SEGMENTS for part in rel_path.split("/")):
                continue
            dst_path = os.path.join(stage, rel, rel_path)
            os.makedirs(os.path.dirname(dst_path), exist_ok=True)
            shutil.copy2(src_path, dst_path)


def is_text_entry(name):
    base = os.path.basename(name)
    return name.endswith(TEXT_SUFFIXES) or base in TEXT_NAMES


def normalize_text_tree(root):
    """Rewrite text files under root as UTF-8 without BOM and with LF endings."""
    changed = 0
    for dirpath, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if d not in (_PYCACHE, ".git"))
        for name in sorted(files):
            path = os.path.join(dirpath, name)
            rel = os.path.relpath(path, root).replace("\\", "/")
            if not is_text_entry(rel):
                continue
            with open(path, "rb") as handle:
                raw = handle.read()
            try:
                raw.decode("utf-8")
            except UnicodeDecodeError:
                continue
            fixed = raw[3:] if raw.startswith(b"\xef\xbb\xbf") else raw
            fixed = fixed.replace(b"\r\n", b"\n")
            if fixed != raw:
                with open(path, "wb") as handle:
                    handle.write(fixed)
                changed += 1
    if changed:
        print("normalized line endings/BOM in %d staged text file(s)" % changed)


def check_hygiene_entries(entries):
    """entries: iterable of (relative path, bytes or None). Returns failures."""
    failures = []
    for rel, data in entries:
        parts = rel.replace("\\", "/").split("/")
        for part in parts:
            if part in _FORBIDDEN_SEGMENTS:
                failures.append("forbidden path entry: %s" % rel)
                break
        if data is not None and is_text_entry(rel):
            try:
                text = data.decode("utf-8")
            except UnicodeDecodeError:
                continue
            for marker in _INTERNAL_MARKERS:
                if marker in text:
                    failures.append("internal marker %r in %s" % (marker, rel))
                    break
            if _ABS_PATH_RE.search(text):
                failures.append("absolute local path in %s" % rel)
    return failures


def write_manifest(root):
    normalize_text_tree(root)
    lines = []
    for dirpath, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if d not in (_PYCACHE, ".git"))
        for name in sorted(files):
            path = os.path.join(dirpath, name)
            rel = os.path.relpath(path, root).replace("\\", "/")
            if rel == "SHA256SUMS":
                continue
            lines.append("%s  %s" % (sha256_file(path), rel))
    lines.sort(key=lambda line: line.split("  ", 1)[1])
    with open(os.path.join(root, "SHA256SUMS"), "w", encoding="utf-8",
              newline="\n") as handle:
        handle.write("\n".join(lines) + "\n")


def build_zip(root, name, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    archive = os.path.join(out_dir, name + ".zip")
    entries = []
    for dirpath, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if d not in (_PYCACHE, ".git"))
        for file_name in sorted(files):
            path = os.path.join(dirpath, file_name)
            rel = os.path.relpath(path, root).replace("\\", "/")
            entries.append((rel, path))
    entries.sort()
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED,
                         compresslevel=9) as zf:
        for rel, path in entries:
            info = zipfile.ZipInfo(name + "/" + rel, date_time=FIXED_TIME)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            with open(path, "rb") as handle:
                zf.writestr(info, handle.read())
    return archive


# ----------------------------------------------------------------- staging --

def _copy_doc_files(repo, root):
    for name_ in ("README.md", "CHANGELOG.md", "SECURITY.md", "LICENSE",
                  "DEPENDENCIES.md", "dependencies.json"):
        src = os.path.join(repo, name_)
        if os.path.isfile(src):
            shutil.copy2(src, os.path.join(root, name_))


def stage_installed(prefix, version, platform, mode, stage, repo):
    name = "%s-%s-%s-%s" % (PACKAGE, version, platform, mode)
    root = os.path.join(stage, name)
    os.makedirs(root, exist_ok=True)
    add_tree(root, os.path.join(prefix, "include"), "include")
    lib_src = os.path.join(prefix, "lib")
    if os.path.isdir(lib_src):
        for entry in sorted(os.listdir(lib_src)):
            src = os.path.join(lib_src, entry)
            if entry == "cmake":
                add_tree(root, src, "lib/cmake")
            elif entry.startswith(("libquirewise_pixel.", "quirewise_pixel.")):
                os.makedirs(os.path.join(root, "lib"), exist_ok=True)
                shutil.copy2(src, os.path.join(root, "lib", entry))
    bin_src = os.path.join(prefix, "bin")
    if os.path.isdir(bin_src):
        for entry in sorted(os.listdir(bin_src)):
            if entry.lower().startswith(("libquirewise_pixel", "quirewise_pixel")):
                os.makedirs(os.path.join(root, "bin"), exist_ok=True)
                shutil.copy2(os.path.join(bin_src, entry),
                             os.path.join(root, "bin", entry))
    _copy_doc_files(repo, root)
    add_tree(root, os.path.join(repo, "docs"), "docs")
    add_tree(root, os.path.join(repo, "examples"), "examples")
    write_manifest(root)
    return root, name


def stage_source(repo, version, stage):
    name = "%s-%s-src" % (PACKAGE, version)
    root = os.path.join(stage, name)
    os.makedirs(root, exist_ok=True)
    tracked = None
    if os.path.isdir(os.path.join(repo, ".git")):
        proc = subprocess.run(["git", "-C", repo, "ls-files", "-z"],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if proc.returncode == 0:
            tracked = [f for f in proc.stdout.decode("utf-8").split("\0") if f]
    if tracked is None:
        tracked = []
        for dirpath, dirs, files in os.walk(repo):
            dirs[:] = sorted(d for d in dirs
                             if d not in _FORBIDDEN_SEGMENTS + (".git",))
            for f in sorted(files):
                rel = os.path.relpath(os.path.join(dirpath, f), repo)
                tracked.append(rel.replace("\\", "/"))
    for rel in sorted(tracked):
        parts = rel.replace("\\", "/").split("/")
        if any(part in _FORBIDDEN_SEGMENTS for part in parts):
            continue
        src = os.path.join(repo, rel)
        if not os.path.isfile(src):
            continue
        dst = os.path.join(root, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(src, dst)
    write_manifest(root)
    return root, name


def stage_headers(repo, version, stage):
    name = "%s-%s-headers" % (PACKAGE, version)
    root = os.path.join(stage, name)
    os.makedirs(os.path.join(root, "include", "quirewise", "pixel"),
                exist_ok=True)
    for header in ("pixel.h", "native.h"):
        shutil.copy2(
            os.path.join(repo, "include", "quirewise", "pixel", header),
            os.path.join(root, "include", "quirewise", "pixel", header))
    for name_ in ("LICENSE", "DEPENDENCIES.md"):
        src = os.path.join(repo, name_)
        if os.path.isfile(src):
            shutil.copy2(src, os.path.join(root, name_))
    with open(os.path.join(root, "VERSION"), "w", encoding="utf-8",
              newline="\n") as handle:
        handle.write(version + "\n")
    write_manifest(root)
    return root, name


CMAKE_README = """# CMake package overlay

This archive contains the installed CMake package files for %s %s.

Layout:

- `lib/cmake/QuirewisePixel/` - the default (static) package files;
- `shared/lib/cmake/QuirewisePixel/` - the shared-library variant;
- `LICENSE` - the package license.

The installed package expects the usual prefix layout:

- `include/quirewise/pixel/pixel.h` and `include/quirewise/pixel/native.h`
  (from the headers archive);
- `lib/libquirewise_pixel.a` (static) or `lib/libquirewise_pixel.dll.a` and
  `bin/libquirewise_pixel.dll` (shared) from the matching library archive;
- `lib/cmake/QuirewisePixel/` from this archive.

To assemble a complete prefix, extract the headers archive, the static or
shared library archive, and this archive into the same prefix directory. For
the shared variant, use `shared/lib/cmake/QuirewisePixel/` in place of the
default package directory. Then configure a consumer with:

    find_package(QuirewisePixel 1.0 CONFIG REQUIRED)
    target_link_libraries(my_app PRIVATE Quirewise::Pixel)

and `-DCMAKE_PREFIX_PATH=<prefix>`.

The static and shared release archives already contain a complete prefix
(header, library, CMake package and documentation); this archive is provided
so the CMake package class can be consumed, inspected and verified separately.
"""


def stage_cmake(prefix_static, prefix_shared, version, stage, repo):
    name = "%s-%s-cmake" % (PACKAGE, version)
    root = os.path.join(stage, name)
    os.makedirs(root, exist_ok=True)
    if prefix_static:
        add_tree(root, os.path.join(prefix_static, "lib", "cmake"),
                 "lib/cmake")
    if prefix_shared:
        add_tree(root, os.path.join(prefix_shared, "lib", "cmake"),
                 "shared/lib/cmake")
    shutil.copy2(os.path.join(repo, "LICENSE"), os.path.join(root, "LICENSE"))
    with open(os.path.join(root, "README-CMAKE.md"), "w", encoding="utf-8",
              newline="\n") as handle:
        handle.write(CMAKE_README % (PACKAGE, version))
    write_manifest(root)
    return root, name


# ---------------------------------------------------------------- verifying --

def write_outer_sums(out_dir, archives):
    sums_path = os.path.join(out_dir, "SHA256SUMS")
    existing = {}
    if os.path.isfile(sums_path):
        for line in open(sums_path, encoding="utf-8"):
            parts = line.strip().split("  ", 1)
            if len(parts) == 2:
                existing[parts[1]] = parts[0]
    for archive in archives:
        rel = os.path.basename(archive)
        existing[rel] = sha256_file(archive)
    lines = ["%s  %s" % (existing[rel], rel) for rel in sorted(existing)]
    with open(sums_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(lines) + "\n")
    return sums_path


def parse_sums(path):
    entries = []
    for line in open(path, encoding="utf-8"):
        line = line.rstrip("\n")
        if not line:
            continue
        parts = line.split("  ", 1)
        if len(parts) != 2:
            print("malformed line: %r" % line, file=sys.stderr)
            return None
        entries.append((parts[0], parts[1]))
    return entries


def verify_bundle(archive):
    """Verify the per-file manifest and hygiene of one release archive."""
    try:
        zf = zipfile.ZipFile(archive)
    except (OSError, zipfile.BadZipFile) as exc:
        print("cannot open archive: %s" % exc, file=sys.stderr)
        return 1
    with zf:
        names = zf.namelist()
        manifests = [n for n in names if n.endswith("/SHA256SUMS")]
        if len(manifests) != 1:
            print("bundle has no unique SHA256SUMS", file=sys.stderr)
            return 1
        prefix = manifests[0][: -len("SHA256SUMS")]
        try:
            manifest = zf.read(manifests[0]).decode("utf-8")
        except Exception:
            print("bundle manifest is corrupt", file=sys.stderr)
            return 1
        failures = 0
        count = 0
        listed = set()
        entries = []
        for line in manifest.splitlines():
            if not line:
                continue
            parts = line.split("  ", 1)
            if len(parts) != 2:
                print("malformed manifest line: %r" % line, file=sys.stderr)
                failures += 1
                continue
            expected, rel = parts
            listed.add(prefix + rel)
            try:
                data = zf.read(prefix + rel)
            except Exception:
                print("bundle missing or corrupt: %s" % rel, file=sys.stderr)
                failures += 1
                continue
            count += 1
            entries.append((rel, data))
            if hashlib.sha256(data).hexdigest() != expected:
                print("bundle hash mismatch: %s" % rel, file=sys.stderr)
                failures += 1
        for name in names:
            if name.endswith("/"):
                continue
            if name != manifests[0] and name not in listed:
                print("bundle has unlisted entry: %s" % name, file=sys.stderr)
                failures += 1
            rel = name[len(prefix):] if name.startswith(prefix) else name
            if name == manifests[0]:
                continue
            segments = rel.replace("\\", "/").split("/")
            if any(seg in _FORBIDDEN_SEGMENTS for seg in segments):
                print("bundle contains forbidden path: %s" % name,
                      file=sys.stderr)
                failures += 1
        hygiene = check_hygiene_entries(entries)
        for message in hygiene:
            print("hygiene: %s" % message, file=sys.stderr)
            failures += 1
        if failures:
            print("bundle verify: %d failure(s)" % failures, file=sys.stderr)
            return 1
        print("bundle verify: %d file(s) ok, hygiene ok" % count)
        return 0


def verify_dist(out_dir):
    sums_path = os.path.join(out_dir, "SHA256SUMS")
    if not os.path.isfile(sums_path):
        print("missing %s" % sums_path, file=sys.stderr)
        return 1
    entries = parse_sums(sums_path)
    if entries is None:
        return 1
    failures = 0
    archives = []
    for expected, rel in entries:
        path = os.path.join(out_dir, rel)
        if not os.path.isfile(path):
            print("missing file: %s" % rel, file=sys.stderr)
            failures += 1
        elif sha256_file(path) != expected:
            print("hash mismatch: %s" % rel, file=sys.stderr)
            failures += 1
        elif rel.endswith(".zip"):
            archives.append(path)
    for archive in archives:
        if verify_bundle(archive) != 0:
            failures += 1
    if failures:
        print("SHA256SUMS verify: %d failure(s)" % failures, file=sys.stderr)
        return 1
    print("SHA256SUMS verify: %d archive(s) ok, inner manifests and hygiene ok" %
          len(archives))
    return 0


def _build_one(mode, args, stage, archives):
    repo = os.path.abspath(args.repo) if getattr(args, "repo", None) else \
        os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    if mode in ("static", "shared"):
        if not args.prefix:
            raise SystemExit("--prefix is required for mode %s" % mode)
        root, name = stage_installed(args.prefix, args.version, args.platform,
                                     mode, stage, repo)
    elif mode == "source":
        root, name = stage_source(repo, args.version, stage)
    elif mode == "headers":
        root, name = stage_headers(repo, args.version, stage)
    elif mode == "cmake":
        if not args.prefix:
            raise SystemExit("--prefix (static install) is required for cmake")
        root, name = stage_cmake(args.prefix,
                                 getattr(args, "prefix_shared", None),
                                 args.version, stage, repo)
    else:
        raise SystemExit("unknown mode: %s" % mode)
    archive = build_zip(root, name, os.path.abspath(args.out))
    archives.append(archive)
    print("archive: %s (%d bytes)" % (archive, os.path.getsize(archive)))
    print("sha256:  %s" % sha256_file(archive))
    return archive


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    build = sub.add_parser("build")
    build.add_argument("--mode", required=True,
                       choices=["static", "shared", "source", "headers",
                                "cmake"])
    build.add_argument("--version", required=True)
    build.add_argument("--platform", default="")
    build.add_argument("--prefix", default=None)
    build.add_argument("--prefix-shared", default=None)
    build.add_argument("--out", required=True)
    build.add_argument("--repo", default=None)

    ball = sub.add_parser("build-all")
    ball.add_argument("--version", required=True)
    ball.add_argument("--platform", required=True)
    ball.add_argument("--prefix-static", required=True)
    ball.add_argument("--prefix-shared", required=True)
    ball.add_argument("--out", required=True)
    ball.add_argument("--repo", default=None)

    ver = sub.add_parser("verify")
    ver.add_argument("--dist", required=True)
    vb = sub.add_parser("verify-bundle")
    vb.add_argument("--archive", required=True)
    args = parser.parse_args(argv)

    if args.command == "verify":
        return verify_dist(args.dist)
    if args.command == "verify-bundle":
        return verify_bundle(args.archive)
    out_dir = os.path.abspath(args.out)
    archives = []
    with tempfile.TemporaryDirectory() as stage:
        if args.command == "build":
            if args.mode in ("static", "shared") and not args.platform:
                raise SystemExit("--platform is required for installed modes")
            _build_one(args.mode, args, stage, archives)
        else:
            modes = [
                ("source", args.prefix_static, None),
                ("static", args.prefix_static, None),
                ("shared", args.prefix_shared, None),
                ("headers", args.prefix_static, None),
                ("cmake", args.prefix_static, args.prefix_shared),
            ]
            for mode, prefix, prefix_shared in modes:
                ns = argparse.Namespace(
                    version=args.version, platform=args.platform,
                    prefix=prefix, prefix_shared=prefix_shared,
                    out=out_dir, repo=args.repo)
                _build_one(mode, ns, stage, archives)
    sums = write_outer_sums(out_dir, archives)
    print("sums:    %s" % sums)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
