# D4C-ENGINE

Tool de analiză dinamică a memoriei proceselor pe Linux: găsește și urmărește valorile
dintr-un proces țintă (de ex. un joc) fără să-l oprească.

## Compilare și rulare
```
make
./tests/dummy_target &                          # ținta de test: afișează PID-ul și adresele
./program <pid> [valoare_int32=100]             # Etapa I: caută o valoare în memorie
./benchmarks/r_benchmark <pid> <adresa_big>     # Etapa I: process_vm_readv vs pread vs ptrace
./d4c_track <pid> [interval_s=1] [runde=5]      # Etapa II: ce valori se schimbă (soft-dirty)
```

## Structura
| Fișier | Rol |
|---|---|
| `parser.c/.h` | citește `/proc/PID/maps`, păstrează regiunile `rw-p` |
| `memread.c/.h` | `read_remote()`: `process_vm_readv` care sare peste paginile ilizibile |
| `main.c` | scannerul de valori int32 (Etapa I) |
| `softdirty.c/.h` | `clear_refs` și citirea bitului soft-dirty din `pagemap` (Etapa II) |
| `d4c_track.c` | snapshot + diff doar pe paginile modificate (Etapa II) |
| `benchmarks/r_benchmark.c` | comparația metodelor de citire |
| `tests/dummy_target.c` | proces țintă cu valori cunoscute |

# Etapa I: parser maps și citirea memoriei

## Flux
/proc/PID/maps → parser (regiuni rw-p) → process_vm_readv → buffer local → căutare valoare

## Componente
- **Parser maps:** extrage doar intervalele `rw-p`. Memoria scriibilă și privată conține
  heap-ul, stiva și variabilele globale, adică locul unde stau valorile care se modifică.
  `r-xp`/`r--p` sunt cod și date constante; `[vdso]`/`[vvar]` sunt ignorate.
- **Citire:** `process_vm_readv` copiază într-un singur apel, din kernel direct în bufferul local,
  fără a opri procesul țintă. Regiunile mari se citesc în bucăți de 16 MiB. Dacă o pagină nu se
  poate citi (`EFAULT`), `read_remote()` o umple cu 0 și continuă după ea, deci restul regiunii
  nu se pierde. `EPERM`/`ESRCH` opresc programul cu mesaj de eroare.
- **Căutare:** parcurgere din 4 în 4 octeți (int32 aliniat); adresa reală = start regiune + offset.

## Benchmark (10 MiB, media pe 3 rulări)
| Metodă | Timp (s) | MB/s |
|---|---|---|
| process_vm_readv | 0.0021 | 4868 |
| pread /proc/pid/mem | 0.0028 | 3519 |
| ptrace PEEKDATA | 0.3488 | 29 |

Mediu: Intel Core i7-1355U, kernel `6.12.121+deb13-amd64`, `ptrace_scope = 0`.

## Explicație
- `PEEKDATA` citește un cuvânt de 8 octeți per apel de sistem și oprește procesul țintă, deci
  pentru 10 MiB face ~1,3 milioane de apeluri; costul crește liniar cu numărul lor (~170x mai lent).
- `process_vm_readv` și `pread` citesc blocuri mari într-un apel. `pread` trece în plus prin
  stratul de fișier `/proc/pid/mem`, de aici diferența mică.
- Alegere pentru proiect: `process_vm_readv` (rapid, nu blochează jocul).

## Permisiuni
`process_vm_readv` și `/proc/pid/mem` cer acces de tip ptrace attach, deci depind de Yama
`ptrace_scope` (EPERM dacă e 1 și ținta nu e proces copil, sau dacă e alt utilizator).

# Etapa II: soft-dirty page tracking

## Idee
Kernelul ține pentru fiecare pagină un bit *soft-dirty*: „s-a scris aici de la ultima resetare”.
În loc să recitim toată memoria la fiecare pas, citim doar paginile cu bitul setat.

## Flux
```
clear_refs "4" → snapshot complet (copia de bază)
loop: așteaptă → pagemap (bit 55) → clear_refs "4" → citește doar paginile murdare
      → compară int32 cu copia de bază → afișează schimbările → actualizează copia
```

## Detalii
- **`/proc/PID/clear_refs`:** scrierea `"4"` șterge bitul soft-dirty pentru toate paginile și le
  protejează la scriere; prima scriere următoare a țintei îl setează din nou.
- **`/proc/PID/pagemap`:** câte o intrare `uint64_t` pentru fiecare pagină virtuală, la offsetul
  `(vaddr / page_size) * 8`. Bitul 55 = soft-dirty, 62 = swap, 63 = prezentă în RAM.
  Intrările se citesc în loturi de 4096 (32 KiB = 16 MiB de memorie virtuală pe `pread`).
- **Intervale:** paginile murdare consecutive sunt unite (max 1 MiB, niciodată peste granița unei
  regiuni) și citite cu un singur `process_vm_readv` cu până la `IOV_MAX` (1024) `iovec`-uri.
- **Ordinea operațiilor:** întâi `clear_refs`, apoi snapshot-ul complet, ca nicio scriere să nu
  scape între ele. În fiecare rundă `clear_refs` vine înainte de citirea paginilor, ca o scriere
  din timpul citirii să apară în runda următoare.

## Rezultat pe `dummy_target` (interval 1 s)
```
9 regiuni rw-p, 10.36 MiB
Snapshot complet: 3.334 ms
--- Runda 2 ---
  0x558b90f5e058: 3 -> 4                         <- &g_tick
  3/2651 pagini murdare (0.11%), 3 intervale, 12 KiB citite
  pagemap 0.117 ms | clear_refs 0.040 ms | citire 0.019 ms | 1 valori int32 schimbate
Medie runda soft-dirty: 0.189 ms vs snapshot complet 3.334 ms (x17.7)
```
- Murdare: pagina cu `g_tick` (și `g_hp`, aflat în aceeași pagină, dar valoarea lui nu se schimbă),
  o pagină din libc și stiva. Bufferul `big` de 10 MiB rămâne curat.
- Doar `g_tick` apare ca valoare schimbată, la fiecare rundă cu +1, cum era de așteptat.
- O rundă costă ~0,19 ms față de 3,3 ms pentru o recitire completă. Pe un joc cu sute de MiB
  diferența crește, pentru că timpul rundei depinde de numărul de pagini murdare, nu de memoria totală.

## Permisiuni și cerințe
- Kernel cu `CONFIG_MEM_SOFT_DIRTY=y` (verificat în `/boot/config-$(uname -r)`).
- `clear_refs` poate fi scris doar de proprietarul procesului (sau root).

# Limitări
- Se caută doar int32 aliniat la 4 octeți.
- Regiunile sunt citite o singură dată la pornirea lui `d4c_track`; zonele mapate ulterior
  (heap care crește, `mmap` nou) nu sunt urmărite.
- Între citirea `pagemap` și `clear_refs` există o fereastră mică: o scriere într-o pagină
  curată exact atunci se pierde până la următoarea scriere în aceeași pagină. Pentru valori de joc
  care se schimbă continuu nu contează; soluția exactă ar fi ioctl-ul `PAGEMAP_SCAN` (kernel 6.7+).
- Granularitate: o pagină de 4 KiB; cu Transparent Huge Pages (`always` pe acest sistem) o scriere
  poate murdări 2 MiB.
- `clear_refs` protejează toate paginile la scriere, deci ținta plătește un page fault minor la
  prima scriere în fiecare pagină după fiecare rundă.
- Paginile ilizibile sunt umplute cu 0: la căutarea valorii 0 pot apărea potriviri false.

# Declarație AI
Codul a fost scris cu asistență AI (Claude), apoi revizuit, înțeles și testat de mine:
parserul și cititorul din Etapa I, corecturile ei finale (`memread`, raportarea erorilor,
Makefile) și implementarea Etapei II (`softdirty`, `d4c_track`).
