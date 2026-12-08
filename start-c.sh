#!/usr/bin/env bash
# Jarvis C versiyasini ishga tushirish (dasturchi papkasi uchun).
#
#   bash start-c.sh              oyna bilan (kamera, skelet, rejim)
#   bash start-c.sh --quiet      oynasiz
#   bash start-c.sh --check      faqat yig'ish va tekshirish, ishga tushirmasdan
#   boshqa bayroqlar jarvisd ga uzatiladi: --dry-run, --profile, --source 1, --backend uinput ...
#
# C dasturi o'zgargan bo'lsa, o'zi qayta yig'iladi (make). Ko'rish jarayoni (Python) uchun
# jarvisvenv ishlatiladi.

set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$HERE" || exit 1
BIN="$HERE/c/build/jarvisd"
PY="$HERE/jarvisvenv/bin/python"

if [ -t 1 ]; then B=$'\e[1m'; G=$'\e[32m'; Y=$'\e[33m'; R=$'\e[31m'; N=$'\e[0m'; else B=; G=; Y=; R=; N=; fi
pause_if_tty() { if [ -t 0 ] && [ -t 1 ]; then printf '\nOynani yopish uchun Enter bosing... '; read -r _ || true; fi; }
fail() { printf '\n%s✗ XATO: %s%s\n' "$R" "$1" "$N" >&2; [ -n "${2:-}" ] && printf '  %s\n' "$2" >&2; pause_if_tty; exit 1; }

DEBUG=1; CHECK=0; PASS=()
for a in "$@"; do
    case "$a" in
        --quiet) DEBUG=0 ;;
        --check) CHECK=1 ;;
        *) PASS+=("$a") ;;
    esac
done

# bir vaqtda faqat bitta nusxa
exec 9>"$HERE/.start-c.lock"
flock -n 9 || fail "Jarvis allaqachon ishlayapti." "Avvalgisini to'xtating (oynada Q yoki terminalda Ctrl+C)."

[ -x "$PY" ] || fail "Python muhiti topilmadi: $PY" "Loyiha papkasida: python3.12 -m venv jarvisvenv && source jarvisvenv/bin/activate && pip install -r requirements.txt"

# 1) C dasturini (qayta) yig'ish: o'zgarish bo'lmasa make hech narsa qilmaydi
printf '%sC dasturi tekshirilmoqda...%s\n' "$B" "$N"
if BUILD_LOG="$(make -C "$HERE/c" build/jarvisd 2>&1)"; then
    printf '%s✓ jarvisd tayyor%s\n' "$G" "$N"
elif [ -x "$BIN" ]; then
    printf '%s! Qayta yig'"'"'ib bo'"'"'lmadi, avvalgi yig'"'"'ilgan versiya ishlatiladi.%s\n%s\n' "$Y" "$N" "$(echo "$BUILD_LOG" | tail -5)"
else
    printf '%s\n' "$BUILD_LOG" | tail -15 >&2
    fail "C dasturini yig'ib bo'lmadi." "Kerak bo'lsa: sudo apt install build-essential libsystemd-dev"
fi
[ -x "$BIN" ] || fail "c/build/jarvisd topilmadi."

if [ "$CHECK" = 1 ]; then
    "$BIN" --help >/dev/null 2>&1; [ $? -le 2 ] || fail "jarvisd ishga tushmadi."
    "$PY" -c "import cv2, mediapipe, yaml" 2>/dev/null || fail "Python kutubxonalari yetishmayapti (cv2, mediapipe, yaml)."
    [ -f "$HERE/bridge.py" ] && [ -f "$HERE/config.yaml" ] && [ -f "$HERE/models/hand_landmarker.task" ] \
        || fail "bridge.py, config.yaml yoki models/hand_landmarker.task topilmadi."
    printf '%s✓ Hammasi tayyor: C dasturi, Python muhiti, sozlamalar, model.%s\n' "$G" "$N"
    exit 0
fi

# 2) ishga tushirish
ARGS=(--root "$HERE")
[ "$DEBUG" = 1 ] && ARGS+=(--debug)
printf '\n%sJarvis (C) ishga tushmoqda...%s\n' "$B" "$N"
if [ "$DEBUG" = 1 ]; then
    echo "Kamera oynasi ochiladi. Chiqish: oynada Q yoki terminalda Ctrl+C."
else
    echo "Oynasiz rejim. To'xtatish: Ctrl+C."
fi
echo
if [ ! -t 1 ]; then      # terminalsiz: yozuvlarni faylga
    exec >>"$HERE/start-c.log" 2>&1
fi

"$BIN" "${ARGS[@]}" "${PASS[@]}"
CODE=$?
if [ $CODE -ne 0 ]; then
    printf '\n%s✗ Jarvis xato bilan to'"'"'xtadi (kod %s).%s\n' "$R" "$CODE" "$N" >&2
    pause_if_tty
fi
exit $CODE
