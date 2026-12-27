"""Puts the program with the licenses of its libraries into an archive.

    python tools/package.py --program build/dorli --libraries build/vcpkg_installed/x64-linux --system linux-x64 --out dist
"""

import argparse
import pathlib
import re
import shutil
import tarfile
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
LIBRARIES = ["bzip2", "expat", "liblzma", "libzip", "nlohmann-json", "pcre2", "sqlite3", "utf8proc", "zlib"]
NOT_EVERYWHERE = ["curl", "openssl"]            # the system has its own


def version():
    return re.search(r"project\(dorli-cpp VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text("utf-8")).group(1)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--program", type=pathlib.Path)
    p.add_argument("--libraries", type=pathlib.Path)
    p.add_argument("--system")
    p.add_argument("--out", type=pathlib.Path)
    p.add_argument("--version", action="store_true", help="only print the version")
    args = p.parse_args()
    if args.version:
        print(version())
        return
    name = "dorli-cpp-%s-%s" % (version(), args.system)
    folder = args.out / name
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "licenses").mkdir(parents=True)
    shutil.copy(args.program, folder)
    for file in ("README.md", "LICENSE", "THIRD_PARTY.md"):
        shutil.copy(ROOT / file, folder)
    for library in LIBRARIES + [name for name in NOT_EVERYWHERE if (args.libraries / "share" / name / "copyright").exists()]:
        shutil.copy(args.libraries / "share" / library / "copyright", folder / "licenses" / (library + ".txt"))
    files = sorted(f for f in folder.rglob("*") if f.is_file())
    if args.program.suffix == ".exe":
        out = args.out / (name + ".zip")
        with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
            for f in files:
                z.write(f, f.relative_to(args.out).as_posix())
    else:
        out = args.out / (name + ".tar.gz")
        with tarfile.open(out, "w:gz") as t:
            for f in files:
                info = t.gettarinfo(f, f.relative_to(args.out).as_posix())
                info.uid = info.gid = 0
                info.uname = info.gname = "root"
                info.mode = 0o755 if f.name == "dorli" else 0o644
                with open(f, "rb") as data:
                    t.addfile(info, data)
    shutil.rmtree(folder)
    print(out)


if __name__ == "__main__":
    main()
