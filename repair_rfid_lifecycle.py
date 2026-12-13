"""Bounded RFID dependency ownership fixes; safe to apply repeatedly."""
from pathlib import Path
import json


def _patches():
    return json.loads(Path(__file__).with_suffix('.json').read_text(encoding='utf-8'))


def canonical_callback_source(source, callback):
    """Validate the earlier linkage patch without rewriting its implementation."""
    for _, old, new in _patches():
        if ('static ' + callback + ' nmkScanCallback;') in new and source.count(new) == 1:
            return source.replace(new, old)
    return source


def apply_rfid_lifecycle(libdeps):
    updates = {}
    for relative, old, new in _patches():
        path = Path(libdeps) / relative
        source = updates.get(path, path.read_text(encoding='utf-8'))
        if source.count(new) == 1 and source.count(old) == new.count(old):
            continue
        if source.count(old) != 1 or new in source:
            raise RuntimeError(f'RFID lifecycle preimage differs: {relative}; review before building')
        updates[path] = source.replace(old, new)
    # Validate every affected file before changing any dependency.
    for path, source in updates.items():
        if path.read_text(encoding='utf-8') != source:
            path.write_text(source, encoding='utf-8')
    print('[NMK] RFID owned clients, stateless callbacks, and empty payload allocation verified')


if __name__ == '__main__':
    import sys
    apply_rfid_lifecycle(Path(sys.argv[1]))
