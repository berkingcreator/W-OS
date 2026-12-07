$ErrorActionPreference = "Stop"
$dir = $PWD.Path
if (Test-Path "C:\Program Files\LLVM\bin") { $env:PATH += ";C:\Program Files\LLVM\bin" }
if (Test-Path "C:\Program Files\NASM")     { $env:PATH += ";C:\Program Files\NASM" }

Write-Host "[1/4] boot.asm derleniyor (1024x768x32 + 64-bit + SSE2)..." -ForegroundColor Cyan
nasm -f bin (Join-Path $dir "boot.asm") -o (Join-Path $dir "boot.bin")

Write-Host "[2/4] 3 C modulu derleniyor (kernel, gfx, net)..." -ForegroundColor Cyan
$flags = @("-target","x86_64-unknown-none-elf","-ffreestanding","-fno-stack-protector","-fno-pic","-fno-builtin","-mno-red-zone","-msse2","-mno-avx","-Os")
foreach ($src in @("kernel","gfx","net")) {
    clang @flags -c (Join-Path $dir "$src.c") -o (Join-Path $dir "$src.o")
}

ld.lld -T (Join-Path $dir "linker.ld") -nostdlib -N `
       -o (Join-Path $dir "kernel.elf") `
       (Join-Path $dir "kernel.o") (Join-Path $dir "gfx.o") (Join-Path $dir "net.o")

llvm-objcopy -O binary (Join-Path $dir "kernel.elf") (Join-Path $dir "kernel.bin")

Write-Host "[3/4] WOS-0.0.1-Beta-Final.img olusturuluyor..." -ForegroundColor Cyan
$boot   = [System.IO.File]::ReadAllBytes((Join-Path $dir "boot.bin"))
$kernel = [System.IO.File]::ReadAllBytes((Join-Path $dir "kernel.bin"))
Write-Host ("      kernel.bin: " + [math]::Round($kernel.Length / 1024, 1) + " KB / 120 KB") -ForegroundColor Gray
if ($kernel.Length -gt 122880) { throw "kernel.bin 120 KB sinirini asti!" }

$img = New-Object byte[] 1474560
[Array]::Copy($boot, 0, $img, 0, $boot.Length)
[Array]::Copy($kernel, 0, $img, 2048, $kernel.Length)
[System.IO.File]::WriteAllBytes((Join-Path $dir "WOS-0.0.1-Beta-Final.img"), $img)

Write-Host "[4/4] WOS-0.0.1-Beta-Final.iso olusturuluyor..." -ForegroundColor Cyan
$secSize = 2048; $headerSectors = 21; $imgSectors = [int]($img.Length / $secSize); $totalSectors = $headerSectors + $imgSectors
$iso = New-Object byte[] ($totalSectors * $secSize)
function Set-Both32($b,$o,[uint32]$v){ $le=[BitConverter]::GetBytes($v);$be=$le.Clone();[Array]::Reverse($be);[Array]::Copy($le,0,$b,$o,4);[Array]::Copy($be,0,$b,$o+4,4) }
function Set-Both16($b,$o,[uint16]$v){ $le=[BitConverter]::GetBytes($v);$be=$le.Clone();[Array]::Reverse($be);[Array]::Copy($le,0,$b,$o,2);[Array]::Copy($be,0,$b,$o+2,2) }
function Set-Ascii($b,$o,[string]$s,[int]$p=0){ $by=[Text.Encoding]::ASCII.GetBytes($s); if($p-gt 0){for($i=0;$i-lt $p;$i++){$b[$o+$i]=32}}; [Array]::Copy($by,0,$b,$o,$by.Length) }

$pvd=16*$secSize; $iso[$pvd]=1; Set-Ascii $iso ($pvd+1) "CD001"; $iso[$pvd+6]=1
Set-Ascii $iso ($pvd+8) "WOS001" 32; Set-Ascii $iso ($pvd+40) "WOS001" 32
Set-Both32 $iso ($pvd+80) $totalSectors; Set-Both16 $iso ($pvd+120) 1; Set-Both16 $iso ($pvd+124) 1; Set-Both16 $iso ($pvd+128) $secSize
$rd=$pvd+156; $iso[$rd]=34; Set-Both32 $iso ($rd+2) 19; Set-Both32 $iso ($rd+10) $secSize; $iso[$rd+25]=2; Set-Both16 $iso ($rd+28) 1; $iso[$rd+32]=1
$br=17*$secSize; $iso[$br]=0; Set-Ascii $iso ($br+1) "CD001"; $iso[$br+6]=1; Set-Ascii $iso ($br+7) "EL TORITO SPECIFICATION"
[Array]::Copy([BitConverter]::GetBytes([uint32]20),0,$iso,$br+71,4)
$tm=18*$secSize; $iso[$tm]=255; Set-Ascii $iso ($tm+1) "CD001"; $iso[$tm+6]=1
$rt=19*$secSize; [Array]::Copy($iso,$rd,$iso,$rt,34); [Array]::Copy($iso,$rd,$iso,$rt+34,34); $iso[$rt+67]=1
$ct=20*$secSize; $iso[$ct]=1; $iso[$ct+28]=0xAA; $iso[$ct+29]=0x55; $iso[$ct+30]=0x55; $iso[$ct+31]=0xAA; $iso[$ct+32]=0x88; $iso[$ct+33]=2; $iso[$ct+38]=1
[Array]::Copy([BitConverter]::GetBytes([uint32]21),0,$iso,$ct+40,4)
[Array]::Copy($img,0,$iso,21*$secSize,$img.Length)
[System.IO.File]::WriteAllBytes((Join-Path $dir "WOS-0.0.1-Beta-Final.iso"), $iso)
Write-Host "TAMAMLANDI! WOS-0.0.1-Beta-Final.iso hazir." -ForegroundColor Green
