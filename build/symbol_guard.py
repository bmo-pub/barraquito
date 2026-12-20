"""Symbol guard: a library may export strong global symbols only under bq::, bq_ or bq_c4::."""

import re
import subprocess
from pathlib import Path
from dataclasses import dataclass

ALLOWED_PREFIXES = ('bq::', 'bq_')
SANITIZER_PREFIXES = ('__odr_asan', '___asan', '__asan', '__ubsan', '__sancov')
# What the GNU linkers define in every shared library.
LINKER_SYMBOLS = {'__bss_start', '_edata', '_end', '_init', '_fini'}
SPECIAL_NAME_PREFIX = re.compile(
    r'^(?:(?:vtable|VTT|construction vtable|typeinfo|typeinfo name|guard variable|'
    r'TLS init function|TLS wrapper function|reference temporary #\d+) for |'
    r'(?:non-virtual thunk|virtual thunk|covariant return thunk) to )')

# nm letters: T/D/B/R/G/S/C/I are strong; W/V (weak) and u (GNU unique) are skipped.
NM_STRONG_TYPES = set('TDBRGSCI')

DUMPBIN_SYMBOL = re.compile(
    r'^[0-9A-F]+ [0-9A-F]+ (?P<section>SECT[0-9A-F]+|UNDEF|ABS|DEBUG) +\S+(?: \(\))? +'
    r'(?P<storage_class>\S+) +\| (?P<name>\S+)(?: \((?P<undecorated>.*)\))?$')
DUMPBIN_SELECTION = re.compile(r'selection +(\d+)')
COMDAT_NO_DUPLICATES = '1'
DUMPBIN_EXPORT = re.compile(
    r'^ +\d+ +[0-9A-F]+ +[0-9A-F]+ (?P<name>\S+)(?: = \S+)?(?: \((?P<undecorated>.*)\))?$')


@dataclass(frozen=True)
class Symbol:
    name: str
    shown: str


def nm_strong_symbols(listing):
    symbols = []
    for line in listing.splitlines():
        fields = line.split(' ', 2)
        if len(fields) == 3 and fields[1] in NM_STRONG_TYPES:
            symbols.append(Symbol(fields[2], fields[2]))
    return symbols


def dumpbin_strong_symbols(listing):
    """Defined External symbols, except COMDATs that the linker may pick from several objects."""
    symbols = []
    selections = {}
    last_section = None
    for line in listing.splitlines():
        if line.startswith('COFF SYMBOL TABLE'):
            selections = {}
            continue
        match = DUMPBIN_SYMBOL.match(line)
        if not match:
            selection = DUMPBIN_SELECTION.search(line)
            if selection and last_section:
                selections[last_section] = selection.group(1)
            continue
        section, storage_class = match.group('section'), match.group('storage_class')
        last_section = section if storage_class == 'Static' else None
        if (storage_class == 'External' and section.startswith('SECT') and
                selections.get(section, COMDAT_NO_DUPLICATES) == COMDAT_NO_DUPLICATES):
            name = match.group('name')
            symbols.append(Symbol(name, match.group('undecorated') or name))
    return symbols


def dumpbin_exports(listing):
    symbols = []
    for line in listing.splitlines():
        match = DUMPBIN_EXPORT.match(line)
        if match:
            name = match.group('name')
            symbols.append(Symbol(name, match.group('undecorated') or name))
    return symbols


def strong_symbols(listing, toolchain, shared=False):
    if toolchain == 'msvc':
        return dumpbin_exports(listing) if shared else dumpbin_strong_symbols(listing)
    return nm_strong_symbols(listing)


def entity_name(symbol):
    """The qualified name of a demangled symbol, without its return type or parameters."""
    symbol = SPECIAL_NAME_PREFIX.sub('', symbol)
    closing = {'<': '>', '(': ')', '[': ']', '`': "'"}
    tokens = ['']
    expected = []
    for index, char in enumerate(symbol):
        if expected and char == expected[-1]:
            expected.pop()
        elif char in closing:
            if char == '(' and not expected:
                if tokens[-1]:
                    break
                return entity_name(declarator_group(symbol, index))
            expected.append(closing[char])
        elif char == ' ' and not expected:
            tokens.append('')
            continue
        tokens[-1] += char
    names = [token.lstrip('*&') for token in tokens if token and not token.startswith('`')]
    return names[-1] if names else symbol


def declarator_group(symbol, opening):
    """The text inside the parentheses at `opening`, as in `void (*name(int))(char)`."""
    depth = 0
    for index in range(opening, len(symbol)):
        depth += {'(': 1, ')': -1}.get(symbol[index], 0)
        if depth == 0:
            return symbol[opening + 1:index]
    return symbol[opening + 1:]


def is_allowed(symbol):
    return (symbol.shown.startswith(SANITIZER_PREFIXES) or symbol.shown in LINKER_SYMBOLS or
            entity_name(symbol.shown).startswith(ALLOWED_PREFIXES))


def problem(symbol, expat_names):
    message = (f'barraquito: error: the library exports {symbol.shown}, '
               'which is not under bq::, bq_ or bq_c4::')
    if symbol.name in expat_names:
        message += ('; it comes from Expat, so add this line to src/glue/expat_rename.h:\n'
                    f'#define {symbol.name} bq_{symbol.name}')
    return message


def problems(library_listing, toolchain, expat_listing='', shared=False):
    """Error lines for the strong symbols of `library_listing` outside Barraquito's names.

    For a shared library on MSVC the listing is `dumpbin /exports` of the DLL."""
    expat_names = {symbol.name for symbol in strong_symbols(expat_listing, toolchain)}
    return [problem(symbol, expat_names)
            for symbol in strong_symbols(library_listing, toolchain, shared)
            if not is_allowed(symbol)]


def is_shared_library(path):
    name = Path(path).name
    return name.endswith(('.dll', '.so')) or '.so.' in name


def list_symbols(paths, toolchain, env=None, shared=False):
    if toolchain == 'msvc':
        command = ['dumpbin', '/nologo', '/exports' if shared else '/symbols']
    else:
        command = ['nm', '-gC', '--defined-only']
    if not paths:
        return ''
    return subprocess.run(command + [str(path) for path in paths], env=env, check=True,
                          capture_output=True, text=True).stdout


def check(library, toolchain, expat_objects=(), env=None):
    """Lists the symbols of `library` and returns the guard's error lines."""
    shared = is_shared_library(library)
    return problems(list_symbols([library], toolchain, env, shared), toolchain,
                    expat_listing=list_symbols(expat_objects, toolchain, env), shared=shared)
