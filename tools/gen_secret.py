#!/usr/bin/env python3
"""Генерирует общий секретный ключ связи OBD-узел <-> дисплей и пишет его в
main/d4_secret.h ОБОИХ репозиториев (d4-obd-node и d4-display, лежащих рядом).
Файл в .gitignore - в git ключ попадать не должен.

  python3 d4-display/tools/gen_secret.py          # создать (если ещё нет)
  python3 d4-display/tools/gen_secret.py --force  # заменить ключ (потом перепрошить ОБЕ платы)

Ключ - 16 случайных байт. Из него прошивки выводят ключ AES-CCM для всех
сообщений узла и дисплея (см. espnow_link.c). Замена платы - прошивка той же
сборкой, пара по радио не нужна. Смена ключа - перегенерировать и перепрошить
обе платы.
"""
import secrets
import sys
from pathlib import Path

root = Path(__file__).resolve().parent.parent.parent
targets = [root / "d4-obd-node" / "main" / "d4_secret.h", root / "d4-display" / "main" / "d4_secret.h"]
force = "--force" in sys.argv

existing = [t for t in targets if t.exists()]
if existing and not force:
    # если уже есть хотя бы один - досоздаём недостающий тем же ключом
    src = existing[0].read_text()
    for t in targets:
        if not t.exists() and t.parent.exists():
            t.write_text(src)
            print("скопирован ключ в", t)
    print("ключ уже есть (--force - заменить)")
    sys.exit(0)

key = secrets.token_bytes(16)
body = ("// СЕКРЕТ: общий ключ связи узел <-> дисплей. Сгенерирован tools/gen_secret.py,\n"
        "// в git не коммитится (.gitignore). Должен быть одинаковым в обоих репозиториях.\n"
        "#pragma once\n"
        "#define D4_SECRET_KEY { " + ", ".join(f"0x{b:02x}" for b in key) + " }\n")
for t in targets:
    if t.parent.exists():
        t.write_text(body)
        print("записан", t)
