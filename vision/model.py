"""hand_landmarker.task modelini kerak bo'lsa avtomatik yuklab olish."""
import urllib.request
from pathlib import Path

MIN_SIZE = 1_000_000   # to'liq yuklanmagan faylni aniqlash uchun


def ensure_model(path, url, log=print) -> Path:
    path = Path(path)
    if path.exists() and path.stat().st_size > MIN_SIZE:
        return path
    path.parent.mkdir(parents=True, exist_ok=True)
    log(f"Qo'l modeli yuklanmoqda (bir marta, ~8 MB): {url}")
    tmp = path.with_suffix(".part")
    try:
        urllib.request.urlretrieve(url, tmp)
        if tmp.stat().st_size <= MIN_SIZE:
            raise RuntimeError("yuklangan fayl juda kichik")
    except Exception as e:
        tmp.unlink(missing_ok=True)
        raise RuntimeError(f"Modelni yuklab bo'lmadi ({e}). Qo'lda yuklab, {path} ga qo'ying: {url}") from e
    tmp.rename(path)
    log(f"Model saqlandi: {path}")
    return path
