#!/usr/bin/env python3
# Static check for build/release/BerryOS.vmx: valid guestOS, quoted values,
# referenced files present, IDE boot disk.  No VMware install required.
import os, re, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VMX = os.path.join(ROOT, "build", "release", "BerryOS.vmx")

# VMware guest OS identifiers (Workstation 17 / ESXi). Linux 64-bit family.
VALID_GUEST = {
    "otherLinux-64", "other3xLinux-64", "other26xLinux-64",
    "other24xLinux-64", "otherGuest-64", "genericLinux", "linux-64",
    "other-64", "other",
}

checks = []
def ck(name, ok, detail=""):
    print("  %-28s %s%s" % (name, "ok" if ok else "FAIL", detail))
    checks.append(ok)

if not os.path.isfile(VMX):
    sys.exit("[vmx_check] missing " + VMX)
text = open(VMX, encoding="utf-8").read()

# 1. syntax: every non-comment line is key = "value"
bad = []
for i, line in enumerate(text.splitlines(), 1):
    s = line.strip()
    if not s or s.startswith("#") or s.startswith("!"):
        continue
    if "=" not in s:
        bad.append((i, "no ="))
        continue
    k, v = s.split("=", 1)
    v = v.strip()
    if not k.strip():
        bad.append((i, "empty key"))
    if not (v.startswith('"') and v.endswith('"')):
        bad.append((i, "unquoted value"))
ck("syntax key=value", not bad, " %s" % bad[:3])

# 2. guest OS must be one VMware actually accepts
m = re.search(r'^guestOS\s*=\s*"([^"]+)"', text, re.M)
os_name = m.group(1) if m else ""
ck("guestOS valid", os_name in VALID_GUEST, " (%s)" % os_name)

# 3. every referenced file exists next to the VMX
refs = re.findall(r'fileName\s*=\s*"([^"]+)"', text)
refs = [r for r in refs if not r.startswith("/")]   # skip host paths
for r in refs:
    ck("file " + r, os.path.isfile(os.path.join(os.path.dirname(VMX), r)))

# 4. boot disk must be an IDE device (kernel has no SCSI/AHCI driver)
ck("boot disk on IDE", "ide0:0.fileName" in text and ".vmdk" in text)
ck("no SCSI controller", re.search(r'^scsi\d+\.present\s*=\s*"TRUE"', text, re.M) is None)
ck("legacy BIOS boot", "bios.bootOrder" in text)

if not all(checks):
    sys.exit("[vmx_check] FAIL")
print("[vmx_check] PASS")
