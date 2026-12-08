# Jarvis — C versiyasi (Operatsion tizimlar)

Qo'l ishoralari bilan kompyuterni boshqarish. Asosiy dastur `jarvisd` C tilida yozilgan,
faqat kamera + neyron tarmoq (MediaPipe) Python bola jarayonida qolgan.

## Nega hammasi C emas?

MediaPipe (qo'l nuqtalarini topadigan neyron tarmoq) uchun barqaror C kutubxonasi yo'q —
u faqat Python/C++ (Bazel) orqali ishlaydi. Shuning uchun dastur **ikki jarayonga** bo'lingan:

```
jarvisd (C, ota jarayon) ──fork/execv──► python bridge.py (bola jarayon: kamera + MediaPipe)
        ▲  pipe: qo'l nuqtalari (stdout)            │
        └──────────────────────────────────────────┘
        │  pipe: holat (stdin) ──────────────────────►  (--debug oynasi uchun)
```

C'da: filtr, geometriya, poza aniqlash, qo'llarni kuzatish, holat mashinasi, tizim amallari,
klaviatura/sichqoncha (GNOME portal yoki yadro qurilmasi), jarayonlar, oqimlar, signallar.

## Operatsion tizimlar tushunchalari — kodning qayerida

| Tushuncha | Fayl | Nima qiladi |
|---|---|---|
| Jarayon yaratish: `fork()`, `execv()`, `execvp()` | `src/ipc.c` `spawn_child`, `src/proc.c` `run_cmd` | Python ko'rish jarayoni; `wpctl`, `gio`, `gdbus` buyruqlari |
| Jarayonlararo aloqa (IPC): `pipe()`, `dup2()` | `src/ipc.c` | bolaning stdin/stdout'i ota jarayonga ulanadi; matn protokoli `src/ipc.h` da |
| Oqimlar: `pthread_create/join` | `src/main.c`, `src/input.c` | o'quvchi, ishlovchi, signal va ulanish oqimlari |
| Sinxronizatsiya: mutex + shart o'zgaruvchisi | `src/main.c` (`slot_t`) | "ishlab chiqaruvchi–iste'molchi": eng so'nggi kadr, eskilari tashlanadi |
| Atom amallar: `stdatomic.h` | `src/main.c`, `src/input.c` | to'xtash bayrog'i, kiritish holati (compare-and-swap) |
| Signallar: `pthread_sigmask`, `sigwait` | `src/main.c` `signal_thread` | SIGINT/SIGTERM — to'g'ri to'xtash, SIGCHLD — bola jarayon o'ldi |
| Zombi jarayonlarning oldini olish: `waitpid()` | `src/main.c` `stop_child`, `src/proc.c` | bola jarayon holati doim yig'ib olinadi |
| Vaqt chegarasi: `poll()` + `kill(SIGKILL)` | `src/proc.c` | osilib qolgan buyruq majburan to'xtatiladi |
| Bloklanmaydigan I/O: `O_NONBLOCK`, `EAGAIN` | `src/ipc.c`, `src/main.c` `send_state` | bola sekinlashsa ota jarayon qotmaydi |
| Qurilma bilan ishlash: `ioctl()` | `src/input_uinput.c` | yadroda virtual klaviatura+sichqoncha (`/dev/uinput`) |
| D-Bus (tizim IPC'si): `sd-bus` | `src/input_portal.c` | GNOME Wayland ruxsati, tugma/sichqoncha hodisalari |
| Fayl tizimi: `opendir/readdir`, `open(0600)`, `fchmod`, `mkdir` | `src/actions.c`, `src/input_portal.c` | ilova `.desktop` faylini qidirish, maxfiy tokenni xavfsiz saqlash |
| Vaqt va resurslar: `clock_gettime(CLOCK_MONOTONIC)`, `getrusage` | `src/util.c`, `src/main.c` | kechikish va CPU o'lchovi (`--profile`) |
| Xotira xavfsizligi: AddressSanitizer, UBSan | `Makefile` (`make asan`) | xotira xatolari va aniqlanmagan xatti-harakatni topish |

## Oqimlar va sinxronizatsiya

```
o'quvchi oqim ──(mutex)──► [eng so'nggi kadr uyasi] ──(shart o'zgaruvchisi)──► ishlovchi oqim
   read_frame()                 seq++, eskisi tashlanadi             tracker -> holat mashinasi -> amallar
signal oqimi: sigwait() -> stop bayrog'i -> pthread_cond_broadcast -> hamma oqim to'xtaydi
ulanish oqimi: GNOME ruxsat dialogini kutadi (180 s gacha), asosiy ish to'xtab qolmaydi
```

To'xtash tartibi: ishlovchi tugaydi → barcha tugmalar qo'yib yuboriladi → bolaning stdin'i yopiladi
→ `SIGTERM` (3 s javob bermasa `SIGKILL`) → `waitpid` → oqimlar `join` qilinadi.

## Yig'ish, ishga tushirish, testlar

```bash
cd os-a4-xoldarov/c
make            # build/jarvisd
make test       # C birlik testlari (61 tekshiruv)
make asan       # AddressSanitizer + UBSan bilan
```

Ishga tushirish (loyiha ildizidan, `jarvisvenv` kerak — ko'rish jarayoni uchun):

```bash
cd os-a4-xoldarov
./c/build/jarvisd --debug          # oyna bilan
./c/build/jarvisd                  # oynasiz
./c/build/jarvisd --dry-run        # amallarsiz: "ACTION ..." qatorlari chiqadi
./c/build/jarvisd --profile        # har 5 s: FPS, tashlab ketilgan kadrlar, kechikish, CPU
./c/build/jarvisd --source http://TELEFON_IP:8080/video   # telefon kamerasi
```

**Moslik testi** — C va Python versiyalari bir xil kirishda aynan bir xil amallar va rejim
almashinuvlarini berishini 15 ta ssenariyda tekshiradi (kamerasiz, `jarvisd --replay` orqali):

```bash
cd os-a4-xoldarov
python -m unittest tests.test_c_parity -v
```

## Fayllar

```
src/main.c          oqimlar, signallar, ishga tushirish rejimlari
src/ipc.c/.h        bola jarayon (pipe, fork, dup2, execv) va protokol
src/proc.c/.h       tashqi buyruqlar (fork, execvp, poll, waitpid)
src/state_machine.* rejimlar: SLEEP, IDLE, VOLUME, SCROLL, SWIPE, CURSOR, ZOOM, SWITCH
src/tracking.*      qo'llarni kadrdan kadrga kuzatish
src/hand_state.*    barmoqlar, pinch, poza (histerezis)
src/geometry.*      burchak va masofalar (kaftga normalizatsiya)
src/one_euro.*      1€ filtr
src/motion.*        siltash (halqa bufer)
src/actions.*       tizim amallari (ovoz, media, Telegram, oynalar)
src/input.*         kiritish qatlami (portal / uinput, bosilgan tugmalarni kuzatish)
src/input_portal.c  GNOME RemoteDesktop portal (sd-bus)
src/input_uinput.c  /dev/uinput (ioctl)
src/config.*        config.yaml o'quvchi
tests/test_core.c   birlik testlari
../bridge.py        Python ko'rish jarayoni
```
