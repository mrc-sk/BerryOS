#!/usr/bin/env python3
"""Sync the BerryOS repo to its two homes: Gitee (remote) + a local bare mirror.

Read-only access uses the SSH DeployKey at ~/.ssh/id_ed25519 (pull/fetch only).
Write access uses a Gitee personal access token supplied via the GITEE_TOKEN
environment variable -- NEVER hard-coded or written into this repo.

Usage:
  set GITEE_TOKEN=<your-token>                       # Windows CMD
  # or: export GITEE_TOKEN=<your-token>              # Git Bash
  python tools/sync_repos.py --setup                 # configure remotes + bare mirror
  python tools/sync_repos.py --commit "msg"          # commit tracked changes, then push
  python tools/sync_repos.py --branch v1.0-local     # push to a specific branch
  python tools/sync_repos.py                         # push current HEAD to default branch

Design notes:
  - The remote `gitee` is HTTPS *without* credentials; the token is injected
    only in the push URL at run time, so `git remote -v` never leaks it.
  - `gitee-ro` is the SSH DeployKey (read-only), kept for pull/fetch.
  - The token needs `projects` write scope; it is NOT a public key.
  - Uses official Git for Windows; proxy comes from the environment at run time.
"""
import argparse, os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GIT = r"C:\Program Files\Git\cmd\git.exe"
GITEE_HTTPS = "https://gitee.com/Berrywing/BerryOS.git"
GITEE_SSH = "git@gitee.com:Berrywing/BerryOS.git"
BARE = os.path.abspath(os.path.join(ROOT, "..", "BerryOS-mirror.git"))
DEFAULT_BRANCH = "main"             # 1.0 force-pushed to main; old 0.0.2 history kept as local tag gitee-main-old
if not os.path.isfile(GIT):
    sys.exit("[sync] official git not found at " + GIT)

def run(args, check=True, env=None):
    p = subprocess.run([GIT] + args, cwd=ROOT, env=env or dict(os.environ),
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

def setup():
    have = remotes()
    if "gitee" in have: run(["remote", "set-url", "gitee", GITEE_HTTPS])
    else: run(["remote", "add", "gitee", GITEE_HTTPS])
    if "gitee-ro" in have: run(["remote", "set-url", "gitee-ro", GITEE_SSH])
    else: run(["remote", "add", "gitee-ro", GITEE_SSH])
    if "mirror" in have: run(["remote", "set-url", "mirror", BARE])
    else: run(["remote", "add", "mirror", BARE])
    os.makedirs(os.path.dirname(BARE), exist_ok=True)
    if not os.path.isdir(BARE):
        p = subprocess.run([GIT, "clone", "--bare", ROOT, BARE],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        print(p.stdout.decode("utf-8", errors="replace").rstrip())
        if p.returncode: sys.exit("[sync] bare clone failed")
    print("[sync] remotes ready: gitee(write), gitee-ro(read), mirror(local)")

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--setup", action="store_true")
    ap.add_argument("--commit")
    ap.add_argument("--branch", default=DEFAULT_BRANCH)
    a = ap.parse_args()
    ensure_repo()
    if a.setup:
        setup(); return

    if a.commit:
        msgfile = os.path.join(ROOT, ".git", "SYNCMSG.txt")
        with open(msgfile, "w", encoding="utf-8") as f:
            f.write(a.commit)
        run(["add", "-A"])
        run(["commit", "-F", msgfile], check=False)

    # 1) local bare mirror (no credentials needed)
    if "mirror" in remotes():
        print("[sync] -> local mirror")
        run(["push", "mirror", "HEAD:refs/heads/master"], check=False)

    # 2) Gitee remote, token injected only in this process's push URL
    token = os.environ.get("GITEE_TOKEN", "")
    if not token:
        print("[sync] GITEE_TOKEN not set: skipped remote push (local mirror done)")
        return
    url = "https://Berrywing:%s@gitee.com/Berrywing/BerryOS.git" % token
    print("[sync] -> gitee branch %s" % a.branch)
    rc, _ = run(["push", url, "HEAD:refs/heads/%s" % a.branch], check=False)
    if rc == 0: print("[sync] done")
    else: sys.exit("[sync] gitee push failed (check token scope: projects write)")

if __name__ == "__main__":
    main()
