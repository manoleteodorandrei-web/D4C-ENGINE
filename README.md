# D4C-ENGINE
-- Scanner de memorie ca CheatEngine sau GameConqueror

1.1 -- parser.h parser.c

Intru in harta memoriei procesului (/proc/PID/maps): O lista de de intervale de adrese, extragem doar intervalele cu cu permisiunile rw-p,
memoria in care jocul scrie. 

1.2 -- mem_reader.h mem_reader.c

Pentru fiecare interval extras copiez octetii in propriul meu buffer, parcurg buffer-ul si caut numarul x corespunzator valorii unei proprietati
din joc (HP, Stamina, Ammo, Items).  