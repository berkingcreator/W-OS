# WOS 0.0.1 Beta Final (x86_64)

[./WOS_0.0.1_Beta_Final_Release_x64/VirtualBox_WOS_0.0.1_Beta_Final_07_12_2026_19_23_36.png]

**WOS 0.0.1 Beta Final**, sıfırdan **64-bit x86_64 Assembly (NASM)** ve **freestanding C** ile geliştirilmiş, kendi pencere yöneticisine, RAM dosya sistemine (RAMFS), asenkron TCP/HTTP ağ yığınına ve grafiksel masaüstüne sahip bağımsız bir hobi işletim sistemidir.

## Ekran Görüntüleri

## Ekran Görüntüleri

<p align="center">
  <img src="WOS_0.0.1_Beta_Final_Release_x64/VirtualBox_WOS_0.0.1_Beta_Final_07_12_2026_19_23_36.png" width="48%" />
  <img src="WOS_0.0.1_Beta_Final_Release_x64/VirtualBox_WOS_0.0.1_Beta_Final_07_12_2026_19_23_41.png" width="48%" />
  <img src="WOS_0.0.1_Beta_Final_Release_x64/VirtualBox_WOS_0.0.1_Beta_Final_07_12_2026_19_23_54.png" width="48%" />
  <img src="WOS_0.0.1_Beta_Final_Release_x64/VirtualBox_WOS_0.0.1_Beta_Final_07_12_2026_19_24_16.png" width="48%" />
  <img src="WOS_0.0.1_Beta_Final_Release_x64/VirtualBox_WOS_0.0.1_Beta_Final_07_12_2026_19_24_30.png" width="48%" />
  <img src="WOS_0.0.1_Beta_Final_Release_x64/VirtualBox_WOS_0.0.1_Beta_Final_07_12_2026_19_24_40.png" width="48%" />
</p>

## Özellikler

- **64-bit Long Mode Çekirdek:** 4 GB kimlik eşlemeli (identity-mapped) 2 MB sayfalama, donanımsal SSE2 desteği ve 32 KB'lık hafif çekirdek mimarisi.
- **1024×768 32-bit TrueColor Masaüstü:** Çift tamponlu (double-buffered) titremesiz ekran motoru, 3 duvar kağıdı teması (*WOS Mor*, *Okyanus*, *Zümrüt*) ve donanımsal PIT zamanlamalı akıcı animasyonlar:
  - Çift halkalı WOS amblemli açılış animasyonu ve yumuşak masaüstü geçişi.
  - Ease-out pencere açma, gizleme (`-`), tam ekran (`□`) ve kapatma (`x`) animasyonları.
  - Izgara slotlarına oturan (grid-snap) masaüstü simgeleri, sürükle-bırak ve seçim kutusu.
  - Üst görev çubuğu, tam ekran **Etkinlikler** uygulama görünümü ve yüzen alt Dock.
- **6 Dahili Uygulama:**
  - **WOS Terminal:** 20+ komut, Türkçe Q / İngilizce US klavye desteği.
  - **WOS Web Tarayıcı:** Asenkron Intel e1000 + UDP DNS + TCP HTTP (Port 80) motoru, HTML etiket ayrıştırıcı (`<h1>`, `<p>`, `<li>`, `<a>`), tıklanabilir bağlantılar, geri geçmişi ve sayfa kaydırma.
  - **Dosyalar (RAMFS):** Yeni dosya oluşturma, satır içi ad değiştirme (`Ad Deg.`), silme ve tek tıkla düzenleme.
  - **Not Defteri:** RAMFS dosyalarını anında düzenleme ve kaydetme.
  - **Hesap Makinesi:** Tıklanabilir 4 işlem tuş takımı.
  - **WOS Ayarlar:** Tema, klavye düzeni, simge sıfırlama ve **Sistem Hakkında / Sürüm** kartı (`CPUID` ile canlı işlemci bilgisi).
- **Donanım Sürücüleri:** Direkt PS/2 Klavye (TR-Q / EN-US) & PS/2 Fare, CMOS RTC saat/tarih, PIT zamanlayıcı, PCI veri yolu tarayıcı, Intel PRO/1000 (`e1000`) ağ sürücüsü ve 64-bit ACPI `shutdown`.

## Proje Yapısı

| Dosya | Açıklama |
|---|---|
| `boot.asm` | 16-bit -> VESA VBE 1024×768×32 -> 64-bit Long Mode + SSE2 önyükleyici |
| `linker.ld` | 64-bit çekirdek bellek yerleşimi (`0x10000`) |
| `wos.h` | Ortak yapılar ve modül bildirimleri |
| `kernel.c` | Pencere yöneticisi, RAMFS, terminal ve uygulamalar |
| `gfx.c` | 32-bit çift tamponlu grafik motoru ve PIT zamanlamalı animasyonlar |
| `net.c` | Asenkron Intel e1000, ARP, ICMP Ping, UDP DNS ve TCP HTTP (Port 80) yığını |
| `build.ps1` | Windows 11 tek tıkla `.img` + `.iso` derleme betiği |

## Kendiniz Derlemek İsterseniz

### Windows 11 (PowerShell)

1. **NASM** ve **LLVM** araçlarını kurun:
   ```powershell
   winget install NASM.NASM
   winget install LLVM.LLVM
   ```
2. Proje klasörüne gidip tek komutla derleyin:
   ```powershell
   git clone [https://github.com/berkingcreator/W-OS.git](https://github.com/berkingcreator/W-OS.git)
   cd W-OS\WOS_0.0.1_Beta_Final_Release_x64
   powershell -ExecutionPolicy Bypass -File .\build.ps1
   ```
   Aynı klasörde `WOS-0.0.1-Beta-Final.img` ve `WOS-0.0.1-Beta-Final.iso` dosyaları oluşacaktır.

### Linux (Ubuntu / Debian)

1. Gerekli araçları kurun:
   ```bash
   sudo apt update
   sudo apt install -y nasm clang lld llvm xorriso
   ```
2. Çekirdeği, `.img` ve `.iso` kalıbını derleyin:
   ```bash
   git clone [https://github.com/berkingcreator/W-OS.git](https://github.com/berkingcreator/W-OS.git)
   cd W-OS/WOS_0.0.1_Beta_Final_Release_x64

   nasm -f bin boot.asm -o boot.bin
   for f in kernel gfx net; do
     clang -target x86_64-unknown-none-elf -ffreestanding -fno-stack-protector \
       -fno-pic -fno-builtin -mno-red-zone -msse2 -mno-avx -Os -c "$f.c" -o "$f.o"
   done
   ld.lld -T linker.ld -nostdlib -N -o kernel.elf kernel.o gfx.o net.o
   llvm-objcopy -O binary kernel.elf kernel.bin

   dd if=/dev/zero of=WOS-0.0.1-Beta-Final.img bs=512 count=2880
   dd if=boot.bin of=WOS-0.0.1-Beta-Final.img conv=notrunc
   dd if=kernel.bin of=WOS-0.0.1-Beta-Final.img bs=512 seek=4 conv=notrunc

   mkdir -p iso_root && cp WOS-0.0.1-Beta-Final.img iso_root/
   xorriso -as mkisofs -b WOS-0.0.1-Beta-Final.img -o WOS-0.0.1-Beta-Final.iso iso_root
   ```

### macOS (Homebrew)

1. Gerekli araçları kurun:
   ```bash
   brew install nasm llvm xorriso
   export PATH="$(brew --prefix llvm)/bin:$PATH"
   ```
2. Çekirdeği ve `.iso` kalıbını derleyin:
   ```bash
   git clone [https://github.com/berkingcreator/W-OS.git](https://github.com/berkingcreator/W-OS.git)
   cd W-OS/WOS_0.0.1_Beta_Final_Release_x64

   nasm -f bin boot.asm -o boot.bin
   for f in kernel gfx net; do
     clang -target x86_64-unknown-none-elf -ffreestanding -fno-stack-protector \
       -fno-pic -fno-builtin -mno-red-zone -msse2 -mno-avx -Os -c "$f.c" -o "$f.o"
   done
   ld.lld -T linker.ld -nostdlib -N -o kernel.elf kernel.o gfx.o net.o
   llvm-objcopy -O binary kernel.elf kernel.bin

   dd if=/dev/zero of=WOS-0.0.1-Beta-Final.img bs=512 count=2880
   dd if=boot.bin of=WOS-0.0.1-Beta-Final.img conv=notrunc
   dd if=kernel.bin of=WOS-0.0.1-Beta-Final.img bs=512 seek=4 conv=notrunc

   mkdir -p iso_root && cp WOS-0.0.1-Beta-Final.img iso_root/
   xorriso -as mkisofs -b WOS-0.0.1-Beta-Final.img -o WOS-0.0.1-Beta-Final.iso iso_root
   ```

## Oracle VirtualBox Ayarları

- **Tür / Sürüm:** `Other` / `Other/Unknown (64-bit)`
- **Bellek (RAM):** En az `128 MB`
- **Sistem -> Anakart:** **EFI'yi Etkinleştir** kapalı (Legacy BIOS), **İşaret Aygıtı:** `PS/2 Fare`
- **Depolama:** `WOS-0.0.1-Beta-Final.iso` kalıbını optik sürücüye bağlayın (sabit disk gerekmez)
- **Ağ -> Bağdaştırıcı 1:** `NAT`, **Gelişmiş -> Tür:** `Intel PRO/1000 MT Desktop (82540EM)`

## Terminal Komutları

- **Zaman & Sistem:** `time`, `date`, `uptime`, `neofetch`, `info`, `uname`, `whoami`, `hostname`, `free`, `ps`, `lspci`
- **Dosya (RAMFS):** `ls`, `cat <dosya>`, `touch <dosya>`, `write <dosya> <metin>`, `mv <eski> <yeni>`, `rm <dosya>`, `edit <dosya>`, `df`, `pwd`
- **Ağ & Araçlar:** `ping`, `curl <http://...>`, `calc <a> <op> <b>`, `echo <metin>`, `lang <tr|en>`, `theme <0|1|2>`, `cls`, `reboot`, `shutdown`
