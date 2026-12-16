#!/usr/bin/env python3
"""Sync the BerryOS repo to two destinations: a local bare mirror and GitHub.

Usage:
  python tools/sync_repos.py --setup-github <URL>      # one-time: add remotes
  python tools/sync_repos.py --setup-bare <DIR>        # one-time: local bare mirror
  python tools/sync_repos.py                           # push to all configured remotes
  python tools/sync_repos.py --commit "message"        # commit tracked changes, then push

Notes:
  - Uses the official Git for Windows (handles this machine's MITM proxy).
  - Proxy is read from the environment at run time; never hard-coded.
  - Commit messages are written UTF-8 without BOM into .git/SYNCMSG.txt.
"""
import argparse, os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GIT = r"C:\Program Files\Git\cmd\git.exe"
if not os.path.isfile(GIT):
    sys.exit("[sync] official git not found at " + GIT)

def run(args, check=True):
    env = dict(os.environ)
    p = subprocess.run([GIT] + args, cwd=ROOT, env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = p.stdout.decode("utf-8", errors="replace").strip()
    if out: print(out)
    if check and p.returncode != 0:
        sys.exit("[sync] git %s failed (rc=%d)" % (" ".join(args), p.returncode))
    return p.returncode, out

def ensure_repo():
    if not os.path.isdir(os.path.join(ROOT, ".git")):
        sys.exit("[sync] not a git repository; run 'git init' first")

def remotes():
    _, out = run(["remote"])
    return set(out.split()) if out else set()

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--setup-github", metavar="URL")
    ap.add_argument("--setup-bare", metavar="DIR")
    ap.add_argument("--commit")
    a = ap.parse_args()
    ensure_repo()

    have = remotes()
    if a.setup_github:
        if "github" in have:
            rc, out = run(["remote", "get-url", "github"])
            print("[sync] github already = %s" % out)
            run(["remote", "set-url", "github", a.setup_github])
        else:
            run(["remote", "add", "github", a.setup_github])
        print("[sync] github remote set to %s" % a.setup_github)
        return

    if a.setup_bare:
        bare = os.path.abspath(a.setup_bare)
        os.makedirs(os.path.dirname(bare), exist_ok=True)
        if "mirror" in have:
            run(["remote", "set-url", "mirror", bare])
        else:
            run(["remote", "add", "mirror", bare])
        # Initial bare: clone --bare from this repo so it has full history.
        if not os.path.isdir(bare):
            p = subprocess.run([GIT, "clone", "--bare", ROOT, bare],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            out = p.stdout.decode("utf-8", errors="replace")
            if out: print(out.rstrip())
            if p.returncode: sys.exit("[sync] bare clone failed")
        print("[sync] local bare mirror = %s" % bare)
        return

    if a.commit:
        msgfile = os.path.join(ROOT, ".git", "SYNCMSG.txt")
        with open(msgfile, "w", encoding="utf-8") as f:
            f.write(a.commit)
        run(["add", "-A"])
        run(["commit", "-F", msgfile], check=False)
        print("[sync] committed")

    have = remotes()
    if not have:
        sys.exit("[sync] no remotes configured. Use --setup-github and/or --setup-bare first.")
    for name in sorted(have):
        print("[sync] pushing to %s ..." % name)
        run(["push", name, "HEAD:refs/heads/master"], check=False)
    print("[sync] done")

if __name__ == "__main__":
    main()
