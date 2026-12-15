"""Check public functions and callback typedefs independently of Doxygen rendering."""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[1]
token = re.compile(
    r'(?P<comment>/\*[\s\S]*?\*/|//[^\n]*)'
    r'|^[ \t]*#(?:[^\n\\]|\\[\s\S])*'
    r'|^[ \t]*(?:typedef\s+\w[\w\s*]*?\(\s*\*\s*(?P<callback>rtaa_\w+)\s*\)'
    r'|\w[\w \t*]*?\b(?P<function>rtaa_\w+)\s*)\([^;{}]*\)\s*;'
    r'|\S', re.MULTILINE)

missing = []
total = 0
for header in sorted((root / 'include/rtaa').glob('*.h')):
    source = header.read_text(encoding='utf-8')
    documented = False
    for match in token.finditer(source):
        name = match['function'] or match['callback']
        if name:
            total += 1
            if not documented:
                line = source.count('\n', 0, match.start()) + 1
                missing.append(f'{header.relative_to(root)}:{line}: missing Doxygen for {name}')
        comment = match['comment'] or ''
        documented = comment.startswith(('/**', '/*!', '///', '//!')) and '@file' not in comment
if missing:
    print('\n'.join(missing), file=sys.stderr)
print(f'API documentation: {total - len(missing)}/{total} functions and callback typedefs')
sys.exit(not total or bool(missing))
