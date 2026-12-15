"""Check public version constants against CMake and optional release tag."""
import argparse
from pathlib import Path
import re

parser = argparse.ArgumentParser()
parser.add_argument('--tag')
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
header = (root / 'include/rtaa/version.h').read_text(encoding='utf-8')
parts = []
for component in ('MAJOR', 'MINOR', 'PATCH'):
    numbers = re.findall(rf'^#define RTAA_VERSION_{component}[ \t]+(0|[1-9]\d*)$', header, re.M)
    if len(numbers) != 1:
        parser.error(f'invalid {component} in version.h')
    parts.extend(numbers)
version = '.'.join(parts)
suffix = re.findall(r'^#define RTAA_VERSION_SUFFIX[ \t]+"(-dev|)"$', header, re.M)
cmake = (root / 'CMakeLists.txt').read_text(encoding='utf-8')
if len(suffix) != 1 or f'project(rt_androidauto VERSION {version} LANGUAGES C)' not in cmake:
    parser.error('check version.h suffix and CMake project version')
if args.tag is not None and (suffix[0] or args.tag != 'v' + version):
    parser.error('formal release requires an empty suffix and matching vMAJOR.MINOR.PATCH')
print('SDK version:', version + suffix[0])
