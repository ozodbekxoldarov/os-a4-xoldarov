# Jarvis — qo'l ishoralari bilan kompyuterni boshqarish (C tili)

| | |
|---|---|
| **F.I.Sh** | Xoldarov Ozodbek |
| **Guruh** | SRM002-2 |
| **Fan** | Operatsion tizimlar |
| **Topshiriq** | 4-topshiriq: Erkin mavzu (C tili) |
| **O'qituvchi** | Bekimmetova Durdona |
| **Mavzu** | Jarvis: veb-kamera va qo'l ishoralari bilan Linux kompyuterini boshqaradigan ko'p jarayonli va ko'p oqimli C dasturi |

## Qisqa tavsif

Dastur laptop kamerasi orqali qo'lni kuzatadi va ishoralar bo'yicha kompyuterni boshqaradi:
ovoz balandligi, skroll, oynalar orasida almashish, sichqoncha kursori va kliklar, zoom,
musiqani to'xtatish, Telegram'ni ochish. Ubuntu GNOME (Wayland) uchun yozilgan.

Asosiy dastur `jarvisd` **C tilida** yozilgan (~3800 qator) va Operatsion tizimlar fanining quyidagi
mavzularini amalda ko'rsatadi: **jarayonlar, jarayonlararo aloqa, oqimlar, sinxronizatsiya,
signallar, qurilmalar bilan ishlash (ioctl), fayl tizimi va tizim chaqiruvlari**.

## Nega ikki jarayon (C + Python)?

Qo'l nuqtalarini topadigan neyron tarmoq (Google MediaPipe) uchun barqaror C kutubxonasi yo'q,
u faqat Python/C++ da ishlaydi. Shuning uchun dastur ikki jarayonga bo'lingan: C dasturi
ko'rish jarayonini (kamera + MediaPipe, `bridge.py`) **bola jarayon sifatida ishga tushiradi**
va undan qo'l nuqtalarini `pipe` orqali oladi. Qolgan hamma narsa C da.

```
jarvisd (C, ota jarayon) ──fork/execv──► python bridge.py (bola jarayon: kamera + MediaPipe)
     ▲  pipe: qo'l nuqtalari (stdout)               │
     └─────────────────────────────────────────────┘
     │  pipe: holat (stdin) ─────────────────────────►  (debug oynasi uchun)
```

C da yozilgan qismlar: One Euro filtr, geometriya (burchak/masofa), poza aniqlash (histerezis bilan),
qo'llarni kuzatish, 8 rejimli holat mashinasi, tizim amallari, klaviatura/sichqoncha (GNOME portali
yoki yadro qurilmasi), jarayonlar, oqimlar, signallar, sozlamalar o'quvchisi.

## Operatsion tizimlar tushunchalari: kodning qayerida

| Tushuncha | Fayl | Nima qiladi |
|---|---|---|
| Jarayon yaratish: `fork()`, `execv()`, `execvp()` | `c/src/ipc.c`, `c/src/proc.c` | Python ko'rish jarayoni; `wpctl`, `gio`, `gdbus` buyruqlari |
| Jarayonlararo aloqa: `pipe()`, `dup2()` | `c/src/ipc.c` | bolaning stdin/stdout'i ota jarayonga ulanadi, matn protokoli |
| Oqimlar: `pthread_create/join` | `c/src/main.c`, `c/src/input.c` | o'quvchi, ishlovchi, signal va ulanish oqimlari |
| Sinxronizatsiya: mutex + shart o'zgaruvchisi | `c/src/main.c` | "ishlab chiqaruvchi–iste'molchi": eng so'nggi kadr, eskilari tashlanadi |
| Atom amallar: `stdatomic.h` | `c/src/main.c`, `c/src/input.c` | to'xtash bayrog'i, kiritish holati (compare-and-swap) |
| Signallar: `pthread_sigmask`, `sigwait` | `c/src/main.c` | SIGINT/SIGTERM bilan to'g'ri to'xtash, SIGCHLD — bola jarayon o'ldi |
| Zombi jarayonlarning oldini olish: `waitpid()` | `c/src/main.c`, `c/src/proc.c` | bola jarayon holati doim yig'ib olinadi |
| Vaqt chegarasi: `poll()` + `kill(SIGKILL)` | `c/src/proc.c` | osilib qolgan buyruq majburan to'xtatiladi |
| Bloklanmaydigan I/O: `O_NONBLOCK`, `EAGAIN` | `c/src/ipc.c`, `c/src/main.c` | bola sekinlashsa ota jarayon qotmaydi |
| Qurilma bilan ishlash: `ioctl()` | `c/src/input_uinput.c` | yadroda virtual klaviatura va sichqoncha (`/dev/uinput`) |
| D-Bus (tizim IPC'si): `sd-bus` | `c/src/input_portal.c` | GNOME Wayland ruxsati, tugma va sichqoncha hodisalari |
| Fayl tizimi: `opendir/readdir`, `open(0600)`, `fchmod` | `c/src/actions.c`, `c/src/input_portal.c` | ilova `.desktop` faylini qidirish, maxfiy tokenni xavfsiz saqlash |
| Vaqt va resurslar: `clock_gettime`, `getrusage` | `c/src/util.c`, `c/src/main.c` | kechikish va CPU o'lchovi (`--profile`) |
| Xotira xavfsizligi: AddressSanitizer, UBSan | `c/Makefile` (`make asan`) | xotira xatolari va aniqlanmagan xatti-harakatni topish |

### Oqimlar va sinxronizatsiya

```
o'quvchi oqim ──(mutex)──► [eng so'nggi kadr uyasi] ──(shart o'zgaruvchisi)──► ishlovchi oqim
   read_frame()                 seq++, eskisi tashlanadi             kuzatuv -> holat mashinasi -> amallar
signal oqimi: sigwait() -> stop bayrog'i -> pthread_cond_broadcast -> hamma oqim to'xtaydi
ulanish oqimi: GNOME ruxsat dialogini kutadi (180 s gacha), asosiy ish to'xtab qolmaydi
```

To'xtash tartibi: ishlovchi oqim tugaydi, barcha tugmalar qo'yib yuboriladi, bolaning stdin'i yopiladi,
`SIGTERM` yuboriladi (3 soniyada javob bermasa `SIGKILL`), `waitpid` bilan yig'iladi, oqimlar `join` qilinadi.

## Talablar

- Linux (Ubuntu 24.04+ tavsiya etiladi), `gcc`, `make`, `libsystemd-dev`:
  ```bash
  sudo apt install build-essential libsystemd-dev
  ```
- Kamera bilan ishlash uchun: Python 3.12 va `python3-venv` (MediaPipe uchun), veb-kamera,
  GNOME Wayland sessiyasi.
- **Kamerasiz demo uchun faqat `gcc` va `make` kerak.**

## Yig'ish va ishga tushirish

```bash
git clone https://github.com/ozodbekxoldarov/os-a4-xoldarov.git
cd os-a4-xoldarov
make                 # c/build/jarvisd ni yig'adi
```

### 1) Kamerasiz demo (eng oson)

Dastur yozib olingan qo'l kadrlari (`demo/demo.txt`) bo'yicha ishlaydi va qaysi amal bajarilishini yozadi.
Hech narsa haqiqatan bosilmaydi (xavfsiz).

```bash
make demo
```

Namunaviy chiqish (`ACTION ...` qatorlari = dastur bajarmoqchi bo'lgan amal):

```
Rejim: IDLE -> VOLUME (point)
ACTION volume 1
ACTION volume -1
Rejim: VOLUME -> IDLE (qo'l ko'rinmay qoldi)
ACTION release_all
Rejim: IDLE -> SCROLL (two)
ACTION scroll -1
Rejim: IDLE -> SWIPE (three)
ACTION swipe right
Rejim: IDLE -> SWITCH (palm)
ACTION window_step 1
```

### 2) Haqiqiy kamera bilan

```bash
make venv            # Python muhiti va MediaPipe (birinchi marta, ~200 MB)
make run             # kamera oynasi bilan ishga tushirish
```

Birinchi marta qo'l modeli (~8 MB) avtomatik yuklanadi, GNOME esa "masofadan boshqarish" ruxsatini
so'raydi: **Allow** bosing. Chiqish: oynada `Q` yoki terminalda `Ctrl+C`.

Boshqa bayroqlar: `./c/build/jarvisd --dry-run` (amallarsiz sinov), `--profile` (tezlik hisoboti),
`--source 1` (boshqa kamera), `--backend uinput` (portal o'rniga `/dev/uinput`).

## Ishoralar

| Ishora | Amal |
|---|---|
| ✊ musht | hozirgi harakatni darhol to'xtatadi |
| 🙌 ikkala qo'l ochiq kaft, 0.8 s | uxlash / uyg'onish |
| ☝️ bir barmoq, yuqoriga/pastga | ovoz balandligi |
| ✌️ ikki barmoq, yuqoriga/pastga | skroll |
| ✋ ochiq kaft, sekin o'ngga/chapga | oyna tanlash (Alt+Tab), musht = tanlangan oynani ochish |
| ✋ ochiq kaft, yuqoriga/pastga | barcha oynalar / yopish |
| 3 barmoq siltash | oynalar yoki ish stollari |
| L shakl (bosh barmoq + ko'rsatkich) | kursor; barmoq uchlari tegsa — chap klik, ushlab tursa — drag; bosh + o'rta barmoq — o'ng klik |
| 🤏🤏 ikkala qo'lda pinch, uzoqlashtirish/yaqinlashtirish | zoom |
| ✊✊ ikkala qo'l musht, 0.6 s | ovozni o'chirish/yoqish |
| 👍 bosh barmoq yuqoriga, 0.35 s | musiqa: pauza/davom |
| 🤙 bosh barmoq + jimjiloq, 0.35 s | Telegram'ni ochish |

## Testlar

```bash
make test       # C birlik testlari: 61 tekshiruv
make asan       # AddressSanitizer + UBSan bilan, xotira xatolarisiz o'tadi
make pytest     # Python testlari (102 ta), shu jumladan C bilan moslik testi
```

**Moslik testi** (`tests/test_c_parity.py`): bir xil sun'iy qo'l kadrlari Python va C versiyalariga
beriladi, **15 ssenariyda** ikkalasining amallari va rejim almashinuvlari qadamma-qadam solishtiriladi.
Python versiyasi (`gestures/`, `filters/`, `input_backend/`) C versiyaning mos yozilgan nusxasi bo'lib,
qo'l bilan sinash va solishtirish uchun saqlangan. Qo'shimcha tekshiruvlar: SIGINT/SIGTERM bilan toza
to'xtash, ko'rish jarayoni o'ldirilsa (SIGKILL) ota jarayonning to'g'ri javobi, zombi jarayon qolmasligi.

## Fayl tuzilmasi

```
Makefile              yuqori darajadagi buyruqlar (build, demo, test, asan, run)
c/                    C dasturi
  Makefile            -Wall -Wextra -Wpedantic bilan yig'ish, test, asan
  src/main.c          oqimlar, signallar, ishga tushirish rejimlari
  src/ipc.c           bola jarayon (pipe, fork, dup2, execv) va protokol
  src/proc.c          tashqi buyruqlar (fork, execvp, poll, waitpid)
  src/state_machine.c rejimlar: SLEEP, IDLE, VOLUME, SCROLL, SWIPE, CURSOR, ZOOM, SWITCH
  src/tracking.c      qo'llarni kadrdan kadrga kuzatish
  src/hand_state.c    barmoqlar, pinch, poza (histerezis)
  src/geometry.c      burchak va masofalar (kaftga normalizatsiya)
  src/one_euro.c      1€ filtr
  src/motion.c        siltash (halqa bufer)
  src/actions.c       tizim amallari (ovoz, media, Telegram, oynalar)
  src/input.c         kiritish qatlami (bosilgan tugmalarni kuzatish)
  src/input_portal.c  GNOME RemoteDesktop portal (sd-bus)
  src/input_uinput.c  /dev/uinput (ioctl)
  src/config.c        config.yaml o'quvchi
  tests/test_core.c   C birlik testlari
bridge.py             ko'rish jarayoni: kamera + MediaPipe (C dastur bola jarayon sifatida ishga tushiradi)
vision/               kamera (alohida oqim), MediaPipe o'rami, model yuklash, debug oynasi
gestures/ filters/ input_backend/   Python mos nusxasi (moslik testi uchun)
config.yaml           barcha sozlamalar (sezgirlik, vaqtlar, ishoralar)
demo/demo.txt         kamerasiz demo uchun yozib olingan kadrlar
tests/                Python testlari va C bilan moslik testi
```

## Cheklovlar

- Faqat Linux, asosan Ubuntu GNOME (Wayland) uchun mo'ljallangan: oynalar va sichqoncha boshqaruvi
  GNOME'ning RemoteDesktop portaliga tayanadi.
- Qo'l nuqtalarini topish (MediaPipe) Python da qoldi, chunki uning barqaror C kutubxonasi yo'q.
- Ishoralar chegaralari (`config.yaml`) taxminiy: har bir odamning qo'li va kamerasi bo'yicha
  sozlash kerak bo'lishi mumkin.

## Foydalanilgan manbalar

- One Euro filtr: Casiez, Roussel, Vogel, "1€ Filter: A Simple Speed-based Low-pass Filter for Noisy Input
  in Interactive Systems", CHI 2012 (algoritm asosida qayta yozilgan).
- Qo'l nuqtalari: Google MediaPipe HandLandmarker.
- GNOME RemoteDesktop portali: XDG Desktop Portal hujjatlari; `sd-bus`: libsystemd.
- Linux `uinput`: yadro hujjatlari (`linux/uinput.h`).
