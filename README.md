# D4C-ENGINE

# Arhitectură D4C Engine, etapa 1

## Flux
/proc/PID/maps → maps_parser (regiuni rw-p) → process_vm_readv → buffer local → căutare valoare

## Componente
- **Parser maps:** extrage doar intervalele `rw-p`. Memoria scriibilă și privată conține
  heap-ul, stiva și variabilele globale, adică locul unde stau valorile care se modifică.
  `r-xp`/`r--p` sunt cod și date constante; `[vdso]`/`[vvar]` sunt ignorate.
- **Citire:** `process_vm_readv` copiază într-un singur apel, din kernel direct în bufferul local,
  fără a opri procesul țintă.
- **Căutare:** parcurgere din 4 în 4 octeți (int32 aliniat); adresa reală = start regiune + offset.

## Benchmark (10 MiB, media pe 3 rulări)
| Metodă | Timp (s) | MB/s |
|---|---|---|
| process_vm_readv | ... | ... |
| pread /proc/pid/mem | ... | ... |
| ptrace PEEKDATA | ... | ... |

Mediu: <CPU, kernel `uname -r`, ptrace_scope>.

## Explicație
- `PEEKDATA` citește un cuvânt de 8 octeți per apel de sistem și oprește procesul țintă, deci
  costul crește liniar cu numărul de apeluri.
- `process_vm_readv` și `pread` citesc blocuri mari într-un apel.
- Alegere pentru proiect: `process_vm_readv` (rapid, nu blochează jocul).

## Permisiuni
Accesul depinde de Yama `ptrace_scope` (EPERM dacă e 1 și ținta nu e proces copil).

## Limitări
- Un apel per regiune: o pagină ilizibilă face să se piardă restul regiunii (soluție: chunk-uri).
- Se caută doar int32.

## Declarație AI
Parserul și cititorul au fost scrise cu asistență AI, revizuite, corectate și testate de mine.