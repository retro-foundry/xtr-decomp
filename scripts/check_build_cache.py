"""Enforce the XTR checkout's 4 GiB generated-build limit before a push."""

import os
from pathlib import Path
import stat


ROOT = Path(__file__).resolve().parents[1] / 'build'
LIMIT = 4 * (1 << 30)


def is_link(path):
    info = path.lstat()
    return stat.S_ISLNK(info.st_mode) or bool(getattr(info, 'st_file_attributes', 0) &
           getattr(stat, 'FILE_ATTRIBUTE_REPARSE_POINT', 0))


def main():
    if (ROOT.exists() or ROOT.is_symlink()) and is_link(ROOT):
        raise SystemExit(f'Refusing to follow redirected build cache {ROOT}')
    size = 0
    for folder, dirs, names in os.walk(ROOT, followlinks=False):
        base = Path(folder)
        dirs[:] = [d for d in dirs if not is_link(base / d)]
        for name in names:
            path = base / name
            if not is_link(path):
                info = path.stat()
                if stat.S_ISREG(info.st_mode):
                    size += info.st_size
    print(f'XTR native build cache: {size / (1 << 30):.3f} / 4 GiB')
    return int(size > LIMIT)


if __name__ == '__main__':
    raise SystemExit(main())
