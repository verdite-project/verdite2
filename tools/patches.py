#!/usr/bin/env python3
"""Keep Verdite2's edits to the King's Field II decomp's generated code as patches.

Adapted from Verdite1's tools/patches.py. decomp/ is a git submodule holding the
decomp's US branch (us-port-native) at its pin. It is never edited.

The generated game code (COPIED below) is taken from the commit in patches/BASE,
the export as it was before the port, not from decomp/'s checkout: the pinned
commit already carries the port's edits. Verdite2's edits are patch files
patches/<dir>.patch, with paths relative to the decomp root, so `git apply` at the
root of a copy of the export applies them: one patch per COPIED directory.

The port's own code (platform, renderer, audio, runtime, the PlayStation library
headers) is not copied from the decomp: it lives in port/, which is ours.

Commands:

  apply    Build a work copy (work/ by default). It holds COPIED at patches/BASE,
           committed as "pristine decomp <sha>" and tagged `pristine`, then the
           patches, committed as "patches". Edit it freely. An existing work copy
           with unsaved changes is refused unless --force is given; only empty
           directories and work copies made by patches.py are ever replaced.
           If a patch does not apply, the work copy is tagged `incomplete` and
           save refuses it.

  save     Regenerate patches/ from the work copy's changes. Each patch is the
           diff of the work copy against the `pristine` tag. The saved state is
           committed in the work copy as "patches".

Typical loop:

  python3 tools/patches.py apply
  ... edit work/ (new files and edits are both fine) ...
  python3 tools/patches.py save

Work copies are their own git repos, so always use `git -C work ...`.
"""

import argparse
import io
import re
import os
import shutil
import stat
import subprocess
import sys
import tarfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
COPIED = ["include/kf/area", "include/kf/game", "include/kf/lib", "include/kf/open", "include/kf/end",
          "src/game", "src/lib", "src/open", "src/end", "src/psx",
          "src/fdat02", "src/fdat05", "src/fdat08", "src/fdat11",
          "src/fdat14", "src/fdat17", "src/fdat20", "src/fdat23"]
BASE_FILE = "patches/BASE"  # the decomp commit the copy is made from: the generated export, before the port

PRISTINE = "pristine"
INCOMPLETE = "incomplete"  # tag on a work copy whose patches did not all apply


class Fail(Exception):
    """A user-facing error: printed without a traceback."""


# --- git and filesystem helpers ---------------------------------------------

def rmtree(path):
    """shutil.rmtree that also removes read-only files (git's objects are read-only on Windows)."""
    def make_writable(func, target, _):
        os.chmod(target, stat.S_IWRITE)
        func(target)
    if sys.version_info >= (3, 12):
        shutil.rmtree(path, onexc=make_writable)
    else:
        shutil.rmtree(path, onerror=make_writable)


def git(repo, *args, stdin=None, check=True):
    proc = subprocess.run(["git", "-C", str(repo), *args], input=stdin, capture_output=True)
    if check and proc.returncode:
        err = proc.stderr.decode(errors="replace").strip()
        raise Fail(f"git {args[0]} failed in {repo}:\n{err}")
    return proc


def out_text(proc):
    return proc.stdout.decode(errors="replace").strip()


def head(repo):
    return out_text(git(repo, "rev-parse", "HEAD"))


def commit(repo, message):
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "--allow-empty", "-m", message)


def init_repo(path):
    path.mkdir(parents=True, exist_ok=True)
    git(path, "init", "-q")
    git(path, "config", "user.name", "patches.py")
    git(path, "config", "user.email", "patches.py@localhost")
    git(path, "config", "core.autocrlf", "false")


def has_ref(repo, ref):
    """True if repo is its own git repo (not a directory inside another) and has ref."""
    if not (repo.is_dir() and (repo / ".git").exists()):
        return False
    return git(repo, "rev-parse", "-q", "--verify", ref, check=False).returncode == 0


def clean_dir(path, root):
    """Create an empty directory at path, replacing whatever is there.

    An existing directory is replaced only if it is empty or a work copy made by
    patches.py (a repo tagged `pristine`).
    """
    path = path.resolve()
    unsafe = [root / "decomp", root / "patches", root / ".git"]
    if path == root or path in root.parents or any(path.is_relative_to(u) for u in unsafe):
        raise Fail(f"refusing to replace {path}")
    if path.exists():
        is_ours = has_ref(path, f"refs/tags/{PRISTINE}")
        if path.is_file() or (path.is_dir() and next(path.iterdir(), None) is not None and not is_ours):
            raise Fail(f"refusing to replace {path}: not a work copy made by patches.py (remove it yourself)")
        rmtree(path)
    path.mkdir(parents=True)



def resolve_arg(value, root, default=None):
    """An explicit DIR is relative to the current directory; the default is under the repo root."""
    if value is None:
        return root / default
    return Path(value).resolve()


def in_copied(path):
    return any(path == c or path.startswith(c + "/") for c in COPIED)


# --- building a work copy ----------------------------------------------------

def extract_rev(root, rev, dest):
    """Extract COPIED from the submodule at rev (committed content, not its working tree)."""
    decomp = root / "decomp"
    if not (decomp / ".git").exists():
        raise Fail(f"{decomp} is not checked out (git submodule update --init decomp)")
    sha = out_text(git(decomp, "rev-parse", "--verify", f"{rev}^{{commit}}"))
    # Not every commit has every COPIED path (src/nonmatching may be absent), so ask first.
    present = [c for c in COPIED if out_text(git(decomp, "ls-tree", "--name-only", sha, "--", c))]
    if present:
        tar = git(decomp, "-c", "core.autocrlf=false", "archive", "--format=tar", sha, "--", *present).stdout
        with tarfile.open(fileobj=io.BytesIO(tar)) as archive:
            if hasattr(tarfile, "data_filter"):
                archive.extractall(dest, filter="data")
            else:
                archive.extractall(dest)
        # Stage the executable bits from the decomp's tree: on Windows (core.filemode false) git
        # cannot see them on disk, and the patches would flip those files' modes.
        tree = out_text(git(decomp, "ls-tree", "-r", sha, "--", *present)).splitlines()
        executable = [line.split("\t", 1)[1] for line in tree if line.startswith("100755 ")]
        git(dest, "add", "-A")
        if executable:
            git(dest, "update-index", "--chmod=+x", "--", *executable)
    return sha


def make_pristine(work, root, rev):
    """Make work a fresh repo whose only commit is COPIED at rev. Returns the sha of rev."""
    init_repo(work)
    sha = extract_rev(root, rev, work)
    commit(work, f"pristine decomp {sha}")
    return sha


def base_rev(root):
    """The decomp commit that patches/ is relative to (patches/BASE)."""
    return (root / BASE_FILE).read_text().strip()


def patch_files(root):
    base = root / "patches"
    if not base.is_dir():
        return []
    return sorted(base.rglob("*.patch"), key=lambda p: p.relative_to(base).as_posix())


def apply_patches(work, root):
    for patch in patch_files(root):
        name = patch.relative_to(root / "patches").as_posix()
        if not patch.read_bytes().strip():
            continue
        proc = git(work, "apply", "--index", "--whitespace=nowarn", str(patch), check=False)
        if proc.returncode:
            err = proc.stderr.decode(errors="replace").strip()
            raise Fail(f"patch {name} does not apply to the pristine copy "
                       f"(work copy left at {work}):\n{err}")
    commit(work, "patches")


def has_unsaved(work):
    """True if work has changes not saved to patches/: uncommitted, or commits not made by apply or save."""
    if out_text(git(work, "status", "--porcelain")):
        return True
    subjects = out_text(git(work, "log", "--format=%s", f"{PRISTINE}..HEAD")).splitlines()
    return any(s != "patches" for s in subjects)


def cmd_apply(args, root):
    work = resolve_arg(args.out, root, "work")
    incomplete = has_ref(work, f"refs/tags/{INCOMPLETE}")
    if not args.force and not incomplete and has_ref(work, f"refs/tags/{PRISTINE}") and has_unsaved(work):
        raise Fail(f"work copy {work} has unsaved changes: run `python3 tools/patches.py save` first, "
                   "or pass --force to discard them")
    clean_dir(work, root)
    sha = make_pristine(work, root, base_rev(root))
    git(work, "tag", PRISTINE)
    git(work, "tag", INCOMPLETE)
    apply_patches(work, root)
    git(work, "tag", "-d", INCOMPLETE)
    print(f"work copy: {work}  (pristine decomp {sha[:12]} + patches)")


# --- patches/ from a work copy -----------------------------------------------

def patch_specs():
    """(patch file relative to patches/, git pathspec) for every patch file save manages."""
    return [(f"{c}.patch", c) for c in COPIED]


def save(work, root, base=PRISTINE):
    if git(work, "rev-parse", "-q", "--verify", f"{base}^{{commit}}", check=False).returncode:
        raise Fail(f"{work} has no `{base}` tag: it is not a work copy made by apply")
    if has_ref(work, f"refs/tags/{INCOMPLETE}"):
        raise Fail(f"{work} is incomplete: its patches did not all apply, so saving it would drop "
                   "the rest. Fix the patch, then run apply again")
    if out_text(git(work, "diff", "--name-only", "--diff-filter=U")):
        raise Fail(f"{work} has unresolved conflicts: resolve them and `git add` the files first")
    git(work, "add", "-A")

    patches_dir = root / "patches"
    changed = []
    for name, pathspec in patch_specs():
        target = patches_dir / name
        data = git(work, "diff", "--cached", "--binary", "--full-index", "--no-renames",
                   "--no-color", "--no-ext-diff", "--src-prefix=a/", "--dst-prefix=b/",
                   base, "--", pathspec).stdout
        old = target.read_bytes() if target.exists() else None
        new = data if data.strip() else None
        if new == old:
            continue
        if new is None:
            target.unlink()
            changed.append(f"  removed  {name}")
        else:
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(new)
            changed.append(f"  {'new' if old is None else 'updated':8} {name}")
    # what is saved is committed, so apply can tell saved work from unsaved
    if git(work, "diff", "--cached", "--quiet", check=False).returncode:
        git(work, "commit", "-q", "-m", "patches")
    return changed


def cmd_save(args, root):
    work = resolve_arg(args.source, root, "work")
    changed = save(work, root)
    print(f"saved from {work}:")
    print("\n".join(changed) if changed else "  no patch files changed")


# --- command line -------------------------------------------------------------

def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Maintain the PC port's patches against the decomp submodule. "
                    "See the module docstring (python3 tools/patches.py --help) for the workflow.")
    parser.add_argument("--root", type=Path, default=REPO_ROOT, help=argparse.SUPPRESS)
    sub = parser.add_subparsers(dest="command", required=True, metavar="COMMAND")

    p = sub.add_parser("apply", help="build a work copy: pristine decomp plus the patches")
    p.add_argument("--out", metavar="DIR", help="work copy directory, replaced if it exists "
                                                "(default: work/ in the repo root)")
    p.add_argument("--force", action="store_true", help="replace an existing work copy even if it "
                                                        "has unsaved changes")

    p = sub.add_parser("save", help="regenerate patches/ from a work copy's changes")
    p.add_argument("--from", dest="source", metavar="DIR",
                   help="work copy to save (default: work/ in the repo root)")


    args = parser.parse_args(argv)
    root = args.root.resolve()
    handlers = {"apply": cmd_apply, "save": cmd_save}
    try:
        handlers[args.command](args, root)
    except Fail as exc:
        print(f"patches.py: error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
