"""qnx-python-pyc.py - I stage Python's standard library for the QNX image.

mkqnximage --python=yes copies Python's library, compiles it, then deletes
every .py. On Windows its compile step can fail quietly (it finds the
Microsoft Store "python3" stub), so the image ends up with no .py and no
.pyc files and python3 on QNX dies with "No module named 'encodings'".

I do that step properly with a real host Python of the same 3.x version,
and leave out what a car never needs (tests, GUI, a 69 MB static library).
mkqnximage then sees the folder and uses it as-is.

    python tools/qnx-python-pyc.py C:/Users/me/qnx800 C:/Users/me/Projects/hg-vm
"""
import compileall
import pathlib
import shutil
import sys

SKIP = {"test", "idlelib", "tkinter", "turtledemo", "ensurepip", "lib-dynload",
        "config-3.13", "__pycache__", "site-packages", "_pyrepl", "__phello__"}


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sdp, vm = map(pathlib.Path, sys.argv[1:])
    libs = sorted((sdp / "target/qnx/x86_64/usr/lib").glob("python3.*/lib-dynload"))
    if not libs:
        sys.exit("No QNX Python in the SDP (install 'Utilities - Python').")
    src = libs[0].parent
    version = src.name.removeprefix("python")
    if f"{sys.version_info.major}.{sys.version_info.minor}" != version:
        sys.exit(f"Run me with Python {version}: .pyc files only load on the same version.")

    dst = vm / "output/option_files/opt_python_pyc/pyc"
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst, ignore=lambda d, names: [n for n in names if n in SKIP])

    # legacy=True writes os.pyc next to where os.py was, so it loads with no .py.
    # ddir makes tracebacks on QNX name /system/lib/... instead of my Windows paths.
    if not compileall.compile_dir(str(dst), quiet=1, legacy=True, workers=0,
                                  ddir=f"/system/lib/python{version}"):
        sys.exit("Some files failed to compile.")
    for py in dst.rglob("*.py"):
        py.unlink()
    n = sum(1 for _ in dst.rglob("*.pyc"))
    size = sum(f.stat().st_size for f in dst.rglob("*") if f.is_file()) // 2**20
    print(f"Staged {n} .pyc files ({size} MB) in {dst}")


if __name__ == "__main__":
    main()
