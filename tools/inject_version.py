#!/usr/bin/env python3
"""PlatformIO pre-script: injects AF_FW_VERSION and AF_GIT_HASH (Spec 9.1).

Use in platformio.ini:   extra_scripts = pre:<path>/tools/inject_version.py

Sources of truth (first match wins):
  version : env AF_FW_VERSION, else <repo>/VERSION file, else DEFAULT_VERSION
  git hash: env AF_GIT_HASH,  else `git rev-parse --short=12 HEAD` (+ "-dirty")
            else "nogit" (a warning is printed; set AF_REQUIRE_GIT=1 to make
            this a hard error, which measurement builds should do).
A macro already defined by the project's build_flags is left untouched.
Standalone check:  python tools/inject_version.py --print
"""
import os
import subprocess
import sys

DEFAULT_VERSION = "0.1.0-dev"


def _find_repo():
    """Repo root. SCons exec()s pre-scripts without __file__, so under PlatformIO
    walk up from PROJECT_DIR until a directory containing tools/inject_version.py."""
    try:
        return os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    except NameError:
        d = os.path.abspath(env.subst("$PROJECT_DIR"))  # noqa: F821
        while True:
            if os.path.isfile(os.path.join(d, "tools", "inject_version.py")):
                return d
            if os.path.dirname(d) == d:
                sys.stderr.write("inject_version: ERROR: cannot locate repo root from PROJECT_DIR\n")
                sys.exit(2)
            d = os.path.dirname(d)


REPO = None


def _git_hash():
    h = os.environ.get("AF_GIT_HASH")
    if h:
        return h
    try:
        # Only trust a repository whose top level IS the AutoFuzzer root; a parent
        # repository would yield a hash that does not identify this firmware.
        top = subprocess.run(["git", "-C", REPO, "rev-parse", "--show-toplevel"],
                             capture_output=True, text=True, timeout=10)
        if top.returncode != 0 or os.path.realpath(top.stdout.strip()) != os.path.realpath(REPO):
            return None
        out = subprocess.run(["git", "-C", REPO, "rev-parse", "--short=12", "HEAD"],
                             capture_output=True, text=True, timeout=10)
        if out.returncode != 0:
            return None
        h = out.stdout.strip()
        dirty = subprocess.run(["git", "-C", REPO, "status", "--porcelain"],
                               capture_output=True, text=True, timeout=10).stdout.strip()
        return h + ("-dirty" if dirty else "")
    except (OSError, subprocess.SubprocessError):
        return None


def _version():
    v = os.environ.get("AF_FW_VERSION")
    if v:
        return v
    p = os.path.join(REPO, "VERSION")
    if os.path.isfile(p):
        with open(p, encoding="ascii") as f:
            v = f.read().strip()
        if v:
            return v
    return DEFAULT_VERSION


def resolve():
    global REPO
    if REPO is None:
        REPO = _find_repo()
    ver = _version()
    gh = _git_hash()
    if gh is None:
        if os.environ.get("AF_REQUIRE_GIT") == "1":
            sys.stderr.write("inject_version: ERROR: no git hash available and AF_REQUIRE_GIT=1\n")
            sys.exit(2)
        sys.stderr.write("inject_version: WARNING: no git hash available; using 'nogit' "
                         "(not acceptable for measurement builds)\n")
        gh = "nogit"
    for name, val in (("version", ver), ("git hash", gh)):
        if not all(c.isalnum() or c in "._-+" for c in val):
            sys.stderr.write("inject_version: ERROR: illegal character in %s %r\n" % (name, val))
            sys.exit(2)
    return ver, gh


def _already_defined(env, name):
    for item in env.get("CPPDEFINES", []):
        key = item[0] if isinstance(item, (list, tuple)) else item
        if key == name:
            return True
    return False


try:  # running under PlatformIO / SCons
    Import("env")  # noqa: F821
except NameError:
    if "--print" in sys.argv:
        v, h = resolve()
        print('AF_FW_VERSION="%s" AF_GIT_HASH="%s"' % (v, h))
    else:
        sys.stderr.write(__doc__)
        sys.exit(1)
else:
    _v, _h = resolve()
    _defs = []
    if not _already_defined(env, "AF_FW_VERSION"):  # noqa: F821
        _defs.append(("AF_FW_VERSION", env.StringifyMacro(_v)))  # noqa: F821
    if not _already_defined(env, "AF_GIT_HASH"):  # noqa: F821
        _defs.append(("AF_GIT_HASH", env.StringifyMacro(_h)))  # noqa: F821
    env.Append(CPPDEFINES=_defs)  # noqa: F821
    print("inject_version: AF_FW_VERSION=%s AF_GIT_HASH=%s" % (_v, _h))
