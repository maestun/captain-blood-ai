"""Line-oriented source for the dialogue VM, including opaque disk records."""

import json
from pathlib import Path
import re
import tempfile

import mod_scripts as vm

LANGUAGES = ('de', 'fr', 'en')
OP = {0: 'say', 2: 'effect', 4: 'if', 5: 'at', 6: 'before'}
KIND = {name: kind for kind, name in OP.items()}
FLAGS = '*~!'
TOKEN = re.compile(r'([*~!]*)([^\s\[\]#]+)(?:\[(\d+),(\d+)\])?')


def names(words):
    # Keep identifiers independent of label edits. On a subsequent export,
    # fall back to numeric names if a mod uses duplicate or blank labels.
    labels = [word['label'] for word in words['languages'][2]['words']]
    return [s if re.fullmatch(r'[A-Z0-9_()?=\-]+', s) and labels.count(s) == 1
            else f'@{i}' for i, s in enumerate(labels)]


def symbol(t, labels, flags=True):
    prefix = ''.join(c for i, c in enumerate(FLAGS) if flags and t['flags'] & (1 << i))
    args = '[{},{}]'.format(*t['args']) if 'args' in t else ''
    return prefix + labels[t['id']] + args


def statement(item, labels):
    kind, mode = item['kind'], item['mode']
    if 'payload_hex' in item:
        return f"raw {kind} 0x{mode:02x} {item['payload_hex']}".rstrip()
    if 'tokens' in item:
        args = [symbol(t, labels) for t in item['tokens']]
    else:
        args = [str(x) for x in item['operands']]
    return ' '.join([OP[kind], f'0x{mode:02x}', *args])


def assemble(line, ids):
    op, *fields = line.split()
    if op == 'raw':
        kind, mode, *data = fields
        return dict(kind=int(kind), mode=int(mode, 0), payload_hex=bytes.fromhex(''.join(data)).hex())
    if op not in KIND or not fields:
        raise ValueError(f'expected an instruction and mode, got {line!r}')
    kind = KIND[op]
    item = dict(kind=kind, mode=int(fields[0], 0))
    if kind:
        item['operands'] = [int(x) for x in fields[1:]]
        return item
    tokens = []
    for arg in fields[1:]:
        match = TOKEN.fullmatch(arg)
        if not match or match[2] not in ids:
            raise ValueError(f'unknown token {arg!r}')
        prefix, name, a, b = match.groups()
        token = dict(id=ids[name], flags=sum(1 << i for i,c in enumerate(FLAGS) if c in prefix))
        if a is not None:
            token['args'] = [int(a), int(b)]
        if (token['id'] <= 3) != ('args' in token):
            raise ValueError(f'{name} has incorrect operands')
        tokens.append(token)
    item['tokens'] = tokens
    return item


def lines(path):
    for i, line in enumerate(path.read_text(encoding='utf-8-sig').splitlines(), 1):
        content = line.partition('#')[0].strip()
        if content:
            yield i, content


def export(files, root):
    data = files[vm.FILE]
    words = vm._read_words(data)
    labels = names(words)
    _, base = vm._layout(data)
    for folder in ('words', 'scripts', 'dialogue'):
        (root / folder).mkdir(parents=True, exist_ok=True)
    views = {}
    for lang, group in zip(LANGUAGES, words['languages']):
        views[lang] = []
        text = ''.join(f"{w['id']:03}\t{w['label']}\n" for w in group['words'][1:])
        (root / 'words' / f'{lang}.txt').write_text(text, encoding='utf8')
    (root / 'words/symbols.txt').write_text(
        ''.join(f'{i:03}\t{labels[i]}\n' for i in range(1,121)), encoding='utf8')
    for bank in range(vm.BANKS):
        script = Path(vm._script_name(data, bank)).with_suffix('.txt')
        records, _ = vm._parse_bank(data, bank, base, 0)
        code = ['# * required keyword, ~ hidden, ! ignored in keyword search']
        code.extend(statement(item, labels) for item in records)
        (root / 'scripts' / script).write_text('\n'.join(code)+'\n', encoding='utf8')
        for lang, group in zip(LANGUAGES, words['languages']):
            vocab = [w['label'] for w in group['words']]
            view = views[lang]
            view.append(f'\n[{script.stem}]')
            for n, item in enumerate(records, 2):
                if 'tokens' in item:
                    view.append(f'{n:04}  ' + ' '.join(symbol(t, vocab) for t in item['tokens']))
                elif 'payload_hex' in item:
                    view.append(f'{n:04}  ' + statement(item, labels))
    for lang, view in views.items():
        (root / 'dialogue' / f'{lang}.txt').write_text('\n'.join(view)+'\n', encoding='utf8')
    (root / 'scripts/story.txt').write_text(
        '# Initial story bytes in hex, 16 per row\n' +
        ''.join(data[i:i+16].hex(' ')+'\n' for i in range(0x1730,0x1830,16)), encoding='utf8')


def rebuild(files, root):
    # Regenerate low-level directory and padding metadata from the untouched
    # source. Only the user-facing text is needed in the mod project.
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        manifest = vm.export(files, folder)
        path = folder / 'words.json'
        words = json.loads(path.read_text(encoding='utf8'))
        ids = {name:i for i, name in enumerate(names(words)) if i}
        ids.update({f'@{i}':i for i in range(1,121)})
        for lang, group in zip(LANGUAGES, words['languages']):
            src = root / 'words' / f'{lang}.txt'
            entries = src.read_text(encoding='utf-8-sig').splitlines()
            if len(entries) != 120:
                raise ValueError(f'{src}: expected 120 lines')
            for i, line in enumerate(entries, 1):
                key, tab, label = line.partition('\t')
                if not tab or key != f'{i:03}':
                    raise ValueError(f'{src}:{i}: expected a three-digit ID and tab')
                group['words'][i]['label'] = label
        path.write_text(json.dumps(words), encoding='utf8')
        total = 0
        for bank in manifest['banks']:
            dst = folder / vm.SCRIPT_DIR / bank['script']
            src = root / 'scripts' / dst.with_suffix('.txt').name
            with dst.open('w', encoding='utf8') as out:
                for n, code in lines(src):
                    try:
                        record = assemble(code, ids)
                        vm._encode_record(record, bank['bank'])
                    except (ValueError, KeyError) as error:
                        raise ValueError(f'{src}:{n}: {error}') from error
                    out.write(json.dumps(record)+'\n')
                    total += 1
        if total > vm.MAX_RECORDS:
            raise ValueError(f'too many records ({total})')
        result = vm.rebuild(files, folder)
        files[vm.FILE] = result[vm.FILE]
    story = bytes.fromhex(' '.join(s for _,s in lines(root / 'scripts/story.txt')))
    if len(story) != 256:
        raise ValueError('scripts/story.txt must contain 256 hex bytes')
    files[vm.FILE][0x1730:0x1830] = story
