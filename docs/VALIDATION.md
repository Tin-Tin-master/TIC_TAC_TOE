# Ստուգման արդյունքներ

Ստուգվել է Linux միջավայրում՝ GCC 14.2-ով, ncurses 6-ով և CMake 4.4.5-ով։ Նախագծի աղբյուրները կառուցվում են C11 ռեժիմով։ NixOS-ի shell.nix-ը ներառված է, սակայն հենց NixOS միջավայրում գործարկումը այստեղ առանձին չի փորձարկվել։

| Ստուգում | Արդյունք |
| --- | --- |
| Make-ով մաքուր հավաքում | Անցել է |
| CMake Release հավաքում, `-Wall -Wextra -Wpedantic -Werror` | Անցել է |
| CMake Debug + AddressSanitizer/UndefinedBehaviorSanitizer | Անցել է |
| Core ստուգում՝ ներառյալ 5478 հասանելի 3×3 վիճակ | Անցել է |
| N=4…32, K=3…N, բոլոր 4 հաղթական ուղղությունները | Անցել է |
| 12 server TCP ինտեգրացիոն թեստ | Անցել է |
| 3 իրական ncurses client-ի PTY թեստ | Անցել է |
| Remote STATE-ի ցուցադրում՝ առանց որևէ keyboard input-ի | Անցել է |
| Երկու իրական client + իրական server՝ քայլեր, հաղթանակ, rematch | Անցել է |
| Իրական client-ի հակառակորդի փոխարինում՝ առանց վերագործարկման | Անցել է |
| `--help` և սխալ CLI պարամետրեր | Անցել է |

AddressSanitizer/UndefinedBehaviorSanitizer-ի ընթացքում հիշողության հասանելիության կամ undefined behavior-ի սխալ չի հայտնաբերվել։ LeakSanitizer-ը այս կատարման միջավայրում չի աշխատում ptrace-ի սահմանափակման պատճառով, հետևաբար sanitizer թեստերը կատարվել են `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1`-ով։ Հիշողության արտահոսքի գործիքային ստուգումը հաստատված չէ։

Կրկնելու հիմնական հրամանը՝ `make test` կամ `ctest --test-dir build --output-on-failure`։
