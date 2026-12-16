# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Copyright (C) mrc-sk and imjumping
#
# This program is free software: you can redistribute it and/or modify it under
# the terms of the GNU Affero General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See LICENSE for the full license text and the additional
# non-commercial restriction terms that apply to this software.
# BerryOS build script (no make required).
# Builds x86_64 bootloader + minimal kernel, packs a disk image, optionally runs QEMU.
#
# Usage (PowerShell):
#   .\build.ps1            # build disk.img only
#   .\build.ps1 -Run       # build + launch QEMU
#   .\build.ps1 -Clean     # remove build/ then build
#   .\build.ps1 -Vmdk      # additionally convert disk.img -> berryos.vmdk (VMware)
#
# Tool resolution: uses the tools found on PATH; if not found, tries common install
# locations (LLVM, GnuWin32, QEMU). Override with env vars:
#   $env:LLVM_BIN, $env:QEMU_DIR, $env:NASM_BIN

param(
    [switch]$Run,
    [switch]$Clean,
    [switch]$Vmdk,
    # Force the no-PS2 path in mouse.c.  For testing boot on USB-only hardware
    # and for CI coverage of the absent-controller branch (QEMU always has one).
    [switch]$NoPS2
)

# Regenerate embedded UI translation tables from BUI/BZT/*.bzt.
& "C:\Program Files\Python314\python.exe" (Join-Path $PSScriptRoot "tools/gen_bzt.py") | Out-Host
if ($LASTEXITCODE -ne 0) { throw "gen_bzt failed" }

$ErrorActionPreference = "Stop"

# ---- locate tools ----
function Find-Tool {
    param([string]$Name, [string[]]$ExtraDirs)
    $dirs = @($ExtraDirs)
    if ($env:LLVM_BIN) { $dirs += $env:LLVM_BIN }
    if ($env:NASM_BIN) { $dirs += $env:NASM_BIN }
    if ($env:QEMU_DIR) { $dirs += $env:QEMU_DIR }
    $dirs += @(
        "$env:ProgramFiles\LLVM\bin",
        "${env:ProgramFiles(x86)}\LLVM\bin",
        "$env:ProgramFiles\NASM",
        "${env:ProgramFiles(x86)}\NASM",
        "$env:ProgramFiles\qemu",
        "${env:ProgramFiles(x86)}\qemu",
        "$env:ProgramFiles\GnuWin32\bin"
    )
    foreach ($d in $dirs) {
        if ($d -and (Test-Path $d)) {
            $p = Join-Path $d $Name
            if (Test-Path $p) { return $p }
        }
    }
    # fall back to PATH
    $onPath = Get-Command $Name -ErrorAction SilentlyContinue
    if ($onPath) { return $onPath.Source }
    return $null
}

$CLANG   = Find-Tool "clang.exe"      @()
$LDLD    = Find-Tool "ld.lld.exe"     @()
$OBJCOPY = Find-Tool "llvm-objcopy.exe" @()
$PYTHON  = Find-Tool "python.exe"     @()
$QEMU    = Find-Tool "qemu-system-x86_64.exe" @()
$QEMUIMG = Find-Tool "qemu-img.exe" @()
$NASM    = Find-Tool "nasm.exe"       @()

# nasm not strictly needed for M0 (LLVM assembles boot.S), but resolve if present
$missing = @()
if (-not $CLANG)   { $missing += "clang" }
if (-not $LDLD)    { $missing += "ld.lld" }
if (-not $OBJCOPY) { $missing += "llvm-objcopy" }
if (-not $PYTHON)  { $missing += "python" }
if (-not $QEMU -and $Run) { $missing += "qemu-system-x86_64" }
if (-not $QEMUIMG -and $Vmdk) { $missing += "qemu-img" }
if ($missing.Count) {
    Write-Error "Missing tools: $($missing -join ', '). Run: python tools/setup_toolchain.py"
    exit 1
}

Write-Host "Using:" -ForegroundColor Cyan
Write-Host "  clang   = $CLANG"
Write-Host "  ld.lld  = $LDLD"
Write-Host "  objcopy = $OBJCOPY"
Write-Host "  python  = $PYTHON"
if ($Run) { Write-Host "  qemu    = $QEMU" }

# ---- paths ----
$Root      = $PSScriptRoot
$Build     = Join-Path $Root "build"
$KernDir   = Join-Path $Root "src/kernel"
$BootDir   = Join-Path $Root "src/boot/x86_64"
$IncDir    = Join-Path $KernDir "include"

if ($Clean -and (Test-Path $Build)) { Remove-Item $Build -Recurse -Force }
New-Item -ItemType Directory -Force -Path $Build | Out-Null

$TARGET   = "x86_64-none-elf"
$KCFLAGS  = "-target $TARGET -ffreestanding -mno-red-zone -mcmodel=kernel -nostdlib -nostdinc -Wall -Wextra -O2 -I$IncDir -I$KernDir\drivers -mno-sse -mno-sse2 -mno-avx -mno-mmx"
$KASFLAGS = "-target $TARGET -c"
$BASFLAGS = "-target $TARGET -c"

function Obj { param([string]$rel); Join-Path $Build $rel }

# ---- user programs (M2: init + worker, C + minimal libc) ----
$UserDir = Join-Path $Root "user"
$UserLib = Join-Path $UserDir "lib"
$UCFLAGS = "-target $TARGET -ffreestanding -nostdlib -mno-sse -mno-sse2 -mno-avx -mno-mmx -Wall -Wextra -O2 -I$UserLib"
$userObjDir = Join-Path $Build "user"
New-Item -ItemType Directory -Force -Path $userObjDir | Out-Null

# libc objects (shared by both programs)
$libSources = @(
    (Join-Path $UserLib "syscall.c"),
    (Join-Path $UserLib "string.c"),
    (Join-Path $UserLib "bzt_gen.c"),
    (Join-Path $UserDir "crt0.S")
)
$libObjs = @()
foreach ($s in $libSources) {
    $base = [System.IO.Path]::GetFileNameWithoutExtension($s)
    $o = Join-Path $userObjDir ($base + ".o")
    $libObjs += $o
    Write-Host "CC  $s" -ForegroundColor Gray
    if ($s.EndsWith(".S")) {
        & $CLANG -target $TARGET -c $s -o $o
    } else {
        & $CLANG $UCFLAGS.Split(' ') -c $s -o $o
    }
    if ($LASTEXITCODE -ne 0) { Write-Error "user build failed: $s"; exit 1 }
}

function Build-User {
    param([string]$src, [string]$outElf)
    $o = Join-Path $userObjDir ([System.IO.Path]::GetFileNameWithoutExtension($src) + ".o")
    Write-Host "CC  $src" -ForegroundColor Gray
    & $CLANG $UCFLAGS.Split(' ') -c $src -o $o
    if ($LASTEXITCODE -ne 0) { Write-Error "user build failed: $src"; exit 1 }
    Write-Host "LD  $outElf" -ForegroundColor Gray
    & $LDLD -T (Join-Path $UserDir "user.ld") -o $outElf $o $libObjs
    if ($LASTEXITCODE -ne 0) { Write-Error "user link failed"; exit 1 }
}

$initElf   = Join-Path $Build "init.elf"
$workerElf = Join-Path $Build "worker.elf"
Build-User (Join-Path $UserDir "init.c")   $initElf
Build-User (Join-Path $UserDir "worker.c") $workerElf

$userC = Join-Path $KernDir "user/user_elf.c"
Write-Host "EMBED $initElf + $workerElf -> $userC" -ForegroundColor Gray
& $PYTHON (Join-Path $Root "tools/embed_elf.py") user_elf_init $initElf user_elf_worker $workerElf $userC
if ($LASTEXITCODE -ne 0) { Write-Error "embed failed"; exit 1 }

# ---- kernel C objects ----
$kCFiles = @(
    (Join-Path $KernDir "main.c"),
    (Join-Path $KernDir "mm/pmm.c"),
    (Join-Path $KernDir "mm/slab.c"),
    (Join-Path $KernDir "mm/paging.c"),
    (Join-Path $KernDir "mm/elf.c"),
    (Join-Path $KernDir "lib/kstring.c"),
    (Join-Path $KernDir "sched/sched.c"),
    (Join-Path $KernDir "syscall/syscall.c"),
    (Join-Path $KernDir "user/user_main.c"),
    (Join-Path $KernDir "user/user_elf.c"),
    (Join-Path $KernDir "arch/x86_64/serial.c"),
    (Join-Path $KernDir "arch/x86_64/vga.c"),
    (Join-Path $KernDir "arch/x86_64/gdt.c"),
    (Join-Path $KernDir "arch/x86_64/idt.c"),
    (Join-Path $KernDir "arch/x86_64/isr.c"),
    (Join-Path $KernDir "arch/x86_64/pic.c"),
    (Join-Path $KernDir "drivers/keyboard.c"),
    (Join-Path $KernDir "drivers/mouse.c"),
    (Join-Path $KernDir "drivers/bui.c"),
    (Join-Path $KernDir "drivers/bui/bzt_gen.c"),
    (Join-Path $KernDir "drivers/cjkfont.c"),
    (Join-Path $KernDir "drivers/ime.c"),
    (Join-Path $KernDir "drivers/hid.c"),
    (Join-Path $KernDir "drivers/bppg.c"),
    (Join-Path $KernDir "drivers/tcon.c"),
    (Join-Path $KernDir "drivers/desktop.c"),
    (Join-Path $KernDir "drivers/ata.c"),
    (Join-Path $KernDir "drivers/pci.c"),
    (Join-Path $KernDir "drivers/ahci.c"),
    (Join-Path $KernDir "drivers/fb.c"),
    (Join-Path $KernDir "drivers/dev.c"),
    (Join-Path $KernDir "fs/berryfs.c"),
    (Join-Path $KernDir "sys/syscfg.c"),
    (Join-Path $KernDir "sys/lock.c"),
    (Join-Path $KernDir "sys/installer.c"),
    (Join-Path $KernDir "drivers/fbcon.c"),
    (Join-Path $KernDir "drivers/splash.c"),
    (Join-Path $KernDir "drivers/splash_logo.c"),
    (Join-Path $KernDir "drivers/font8x8.c"),
    (Join-Path $KernDir "drivers/cpu.c"),
    (Join-Path $KernDir "drivers/png.c"),
    (Join-Path $KernDir "drivers/bde.c"),
    (Join-Path $KernDir "arch/x86_64/timer.c")
)
$kObjs = @()
foreach ($c in $kCFiles) {
    $name = [System.IO.Path]::GetFileNameWithoutExtension($c)
    $o = (Obj "kernel") + "_" + $name + ".o"
    $kObjs += $o
    Write-Host "CC  $c" -ForegroundColor Gray
    if ($NoPS2 -and $name -eq "mouse") {
        Write-Host "     (NO_PS2 forced)" -ForegroundColor Yellow
        & $CLANG $KCFLAGS.Split(' ') -DNO_PS2 -c $c -o $o
    } else {
        & $CLANG $KCFLAGS.Split(' ') -c $c -o $o
    }
    if ($LASTEXITCODE -ne 0) { Write-Error "compile failed: $c"; exit 1 }
}

# ---- kernel assembly (entry + interrupt stubs) ----
$startS = Join-Path $KernDir "arch/x86_64/start.S"
$startO = Obj "start.o"
Write-Host "AS  $startS" -ForegroundColor Gray
& $CLANG $KASFLAGS.Split(' ') $startS -o $startO
if ($LASTEXITCODE -ne 0) { Write-Error "asm failed: $startS"; exit 1 }

$intS = Join-Path $KernDir "arch/x86_64/interrupt.S"
$intO = Obj "interrupt.o"
Write-Host "AS  $intS" -ForegroundColor Gray
& $CLANG $KASFLAGS.Split(' ') $intS -o $intO
if ($LASTEXITCODE -ne 0) { Write-Error "asm failed: $intS"; exit 1 }

$swS = Join-Path $KernDir "arch/x86_64/switch.S"
$swO = Obj "switch.o"
Write-Host "AS  $swS" -ForegroundColor Gray
& $CLANG $KASFLAGS.Split(' ') $swS -o $swO
if ($LASTEXITCODE -ne 0) { Write-Error "asm failed: $swS"; exit 1 }

$kAsmObjs = @($startO, $intO, $swO)

# ---- kernel link + strip ----
$kernElf = Obj "kernel.elf"
$kernBin = Obj "kernel.bin"
Write-Host "LD  $kernElf" -ForegroundColor Gray
& $LDLD -T (Join-Path $KernDir "arch/x86_64/kernel.ld") -o $kernElf $kAsmObjs $kObjs
if ($LASTEXITCODE -ne 0) { Write-Error "link failed"; exit 1 }
Write-Host "OBJCOPY $kernBin" -ForegroundColor Gray
& $OBJCOPY -O binary $kernElf $kernBin

# ---- kernel image size -> bootloader transfer length ----
# The self-written bootloader has to be told how much kernel to move to
# 0x100000; the length used to be a hardcoded 96 KiB and silently truncated
# the image once it grew (the boot-splash wordmark alone is >100 KiB of
# .rodata).  Measure the real kernel.bin instead.
$kernBytes   = (Get-Item $kernBin).Length
$kernSectors = [int](& $PYTHON (Join-Path $Root "tools/kern_size.py") $kernBin)
if ($LASTEXITCODE -ne 0) { Write-Error "kern_size failed"; exit 1 }
$kernCopyB   = $kernSectors * 512
Write-Host ("  kernel image: {0} bytes -> {1} sectors ({2} bytes to load)" -f $kernBytes, $kernSectors, $kernCopyB) -ForegroundColor Gray

# ---- ISO installer kernel: same image with SYS_ISINSTALL returning 1 ------
# Only syscall.c changes, so recompile just that file with the macro and
# relink.  The two images are the same size (a single immediate constant),
# which lets the ISO and disk share one bootloader transfer length.
$sysObj  = (Obj "kernel") + "_syscall.o"
$instObj = (Obj "kernel") + "_syscall_installer.o"
$insrcObj  = (Obj "kernel") + "_installer.o"
$insrcInst = (Obj "kernel") + "_installer_installer.o"
Write-Host "CC  syscall.c + installer.c (BERRY_INSTALLER)" -ForegroundColor Gray
& $CLANG $KCFLAGS.Split(' ') -DBERRY_INSTALLER -c (Join-Path $KernDir "syscall/syscall.c") -o $instObj
if ($LASTEXITCODE -ne 0) { Write-Error "installer syscall compile failed"; exit 1 }
& $CLANG $KCFLAGS.Split(' ') -DBERRY_INSTALLER -c (Join-Path $KernDir "sys/installer.c") -o $insrcInst
if ($LASTEXITCODE -ne 0) { Write-Error "installer flag compile failed"; exit 1 }
$instElf = Obj "kernel-installer.elf"
$instBin = Obj "kernel-installer.bin"
$kObjsInst = @($kObjs | ForEach-Object {
    if ($_ -eq $sysObj) { $instObj }
    elseif ($_ -eq $insrcObj) { $insrcInst }
    else { $_ }
})
& $LDLD -T (Join-Path $KernDir "arch/x86_64/kernel.ld") -o $instElf $kAsmObjs $kObjsInst
if ($LASTEXITCODE -ne 0) { Write-Error "installer kernel link failed"; exit 1 }
& $OBJCOPY -O binary $instElf $instBin
Write-Host ("  installer kernel: {0} bytes (normal {1})" -f (Get-Item $instBin).Length, $kernBytes) -ForegroundColor Gray


# ---- bootloader ----
function Build-Boot {
    param([string]$src, [string]$name, [string]$defines)
    $o   = Obj "$name.o"
    $elf = Obj "$name.elf"
    $bin = Obj "$name.bin"
    Write-Host "AS  $src ($name)" -ForegroundColor Gray
    if ($defines) {
        & $CLANG $BASFLAGS.Split(' ') @($defines.Split(' ')) -c $src -o $o
    } else {
        & $CLANG $BASFLAGS.Split(' ') $src -o $o
    }
    if ($LASTEXITCODE -ne 0) { Write-Error "asm failed: $src"; exit 1 }
    Write-Host "LD  $elf" -ForegroundColor Gray
    & $LDLD -T (Join-Path $BootDir "boot.ld") -o $elf $o
    if ($LASTEXITCODE -ne 0) { Write-Error "link failed"; exit 1 }
    Write-Host "OBJCOPY $bin" -ForegroundColor Gray
    & $OBJCOPY -O binary $elf $bin
    return $bin
}
# boot.bin  : ISO variant (El Torito no-emulation, loaded at 0x7C00)
$bootBin   = Build-Boot (Join-Path $BootDir "boot.S") "boot"   "-DKERNEL_COPY_BYTES=$kernCopyB -DKERNEL_SECTORS=$kernSectors"
# stage2.bin: disk variant (DISK_BOOT, loaded by MBR into low memory)
$stage2Bin = Build-Boot (Join-Path $BootDir "boot.S") "stage2" "-DDISK_BOOT -DKERNEL_COPY_BYTES=$kernCopyB -DKERNEL_SECTORS=$kernSectors"
# mbr.bin   : minimal MBR with partition table (LBA 0)
$mbrBin    = Build-Boot (Join-Path $BootDir "mbr.S") "mbr" ""

# bootx64.efi: UEFI variant (PE32+ application with the kernel appended).
# Built from src/boot/x86_64/efi.S; only produced when the toolchain is present.
$efiBin = Obj "bootx64.efi"
Write-Host "EFI  $efiBin" -ForegroundColor Gray
& $PYTHON (Join-Path $Root "tools/mkefi.py") $CLANG $LDLD $OBJCOPY (Join-Path $BootDir "efi.S") $kernBin $efiBin
if ($LASTEXITCODE -ne 0) { Write-Warning "EFI build failed (non-fatal); legacy boot unaffected" }

# esp.img: GPT + FAT32 EFI System Partition holding bootx64.efi.  A VM booted in
# UEFI mode (Hyper-V gen 2, VirtualBox/VMware with EFI) needs this -- there is
# no boot sector to load.  128 MiB because FAT32 is only legal above ~65525
# clusters; tools/mkfat.py re-reads what it wrote before publishing it.
$esp = Obj "esp.img"
Write-Host "ESP  $esp" -ForegroundColor Gray
& $PYTHON (Join-Path $Root "tools/mkfat.py") $esp ("/EFI/BOOT/BOOTX64.EFI:" + $efiBin)
if ($LASTEXITCODE -ne 0) { Write-Warning "ESP image failed (non-fatal); legacy boot unaffected" }

# ---- disk image (MBR + stage2 + kernel) ----
# Regenerate the packed binary desktop definition (build-time source only).
$bde = Join-Path $Root "tools/assets/desk.bde"
& $PYTHON (Join-Path $Root "tools/make_deskbde.py")
if ($LASTEXITCODE -ne 0) { Write-Error "deskbde generation failed"; exit 1 }

$disk = Obj "disk.img"
Write-Host "PACK $disk" -ForegroundColor Gray
$wallpaper = Join-Path $Root "tools/assets/wallpaper.pngx"
if ((Test-Path $wallpaper) -and (Test-Path $bde)) {
    & $PYTHON (Join-Path $Root "tools/mkimage.py") $mbrBin $stage2Bin $kernBin $disk $wallpaper $bde
} elseif (Test-Path $wallpaper) {
    & $PYTHON (Join-Path $Root "tools/mkimage.py") $mbrBin $stage2Bin $kernBin $disk $wallpaper
} else {
    & $PYTHON (Join-Path $Root "tools/mkimage.py") $mbrBin $stage2Bin $kernBin $disk
}
if ($LASTEXITCODE -ne 0) { Write-Error "pack failed"; exit 1 }

# ---- #34: extra wallpapers in BWPX slots 1..3 (slideshow) ------------------
& $PYTHON (Join-Path $Root "tools/install_slideshow.py")
if ($LASTEXITCODE -ne 0) { Write-Error "slideshow install failed"; exit 1 }

Write-Host "Build OK -> $disk" -ForegroundColor Green

# ---- optional VMDK (VMware) ----
if ($Vmdk) {
    $vmdkPath = Obj "berryos.vmdk"
    Write-Host "VMDK $vmdkPath" -ForegroundColor Gray
    & $QEMUIMG convert -f raw -O vmdk $disk $vmdkPath
    if ($LASTEXITCODE -ne 0) { Write-Error "vmdk convert failed"; exit 1 }
    Write-Host "VMware image OK -> $vmdkPath" -ForegroundColor Green
}

# ---- run ----
if ($Run) {
    Write-Host "Launching QEMU..." -ForegroundColor Cyan
    $qargs = @("-cpu", "max",
               "-drive", "file=$disk,format=raw,if=ide",
               "-serial", "stdio",
               "-vga", "std",
               "-display", "gtk",
               "-no-reboot",
               "-no-shutdown")
    $p = Start-Process -FilePath $QEMU -ArgumentList $qargs -NoNewWindow -PassThru
    $p.WaitForExit()
}
