# Operatsion tizimlar, 4-topshiriq: Jarvis (C tili)
#
#   make          C dasturini yig'ish (c/build/jarvisd)
#   make demo     kamerasiz namuna: yozib olingan qo'l kadrlari bo'yicha ishlaydi
#   make test     C birlik testlari (61 tekshiruv)
#   make asan     AddressSanitizer + UBSan bilan testlar (xotira xatolarini topish)
#   make pytest   Python testlari va C bilan moslik testi
#   make venv     ko'rish jarayoni uchun Python muhiti (MediaPipe)
#   make run      kamera bilan ishga tushirish (oyna bilan)
#   make clean

.PHONY: all build demo test asan pytest venv run clean

all: build

build:
	$(MAKE) -C c

demo: build
	./c/build/jarvisd --replay demo/demo.txt

test:
	$(MAKE) -C c test

asan:
	$(MAKE) -C c asan

pytest: build
	python3 -m unittest discover -s tests

venv:
	python3 -m venv jarvisvenv
	jarvisvenv/bin/pip install -r requirements.txt

run: build
	./c/build/jarvisd --debug

clean:
	$(MAKE) -C c clean
