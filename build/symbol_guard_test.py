import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

import symbol_guard

NM_LISTING = '''
mux.o:
0000000000000000 T bq::format::yaml::mux_base()
0000000000000000 W std::vector<int, std::allocator<int> >::~vector()
0000000000000000 u std::_Sp_make_shared_tag::_S_ti()::__tag
0000000000000000 V DW.ref.__gxx_personality_v0
0000000000000010 T leaked_helper(int)
0000000000000000 D vtable for bq::executor
0000000000000000 R typeinfo name for bq::executor
0000000000000000 T bq_c4::yml::parse_in_arena(bq_c4::basic_substring<char const>)
0000000000000000 T bq_XML_Parse
0000000000000000 B std::leaked_global
'''


class NmTest(unittest.TestCase):
    def test_reports_strong_symbols_outside_barraquito_namespaces(self):
        problems = symbol_guard.problems(NM_LISTING, toolchain='gcc')

        self.assertEqual(len(problems), 2)
        self.assertIn('leaked_helper(int)', problems[0])
        self.assertIn('std::leaked_global', problems[1])

    def test_passes_a_clean_listing(self):
        clean = '\n'.join(line for line in NM_LISTING.splitlines() if 'leaked' not in line)

        self.assertEqual(symbol_guard.problems(clean, toolchain='gcc'), [])

    def test_judges_a_template_function_by_its_name_not_its_return_type(self):
        listing = ('0000000000000000 T bool bq::detail::parse<int>(std::string_view, int&)\n'
                   '0000000000000000 T bq::value std::get<bq::value>(std::tuple<bq::value>&)\n'
                   '0000000000000000 T bq::doc::operator()(int) const\n'
                   '0000000000000000 T bq::doc::operator<(bq::doc const&) const\n')

        problems = symbol_guard.problems(listing, toolchain='clang')

        self.assertEqual(len(problems), 1)
        self.assertIn('std::get<bq::value>', problems[0])

    def test_judges_a_function_that_returns_a_function_pointer_by_its_name(self):
        self.assertEqual(
            symbol_guard.entity_name('void (__cdecl*__cdecl bq_c4::get_error_callback(void))'
                                     '(char const *,unsigned __int64)'),
            'bq_c4::get_error_callback')
        self.assertEqual(
            symbol_guard.entity_name('void (*bq_c4::get_error_callback())(char const*, unsigned long)'),
            'bq_c4::get_error_callback')
        self.assertEqual(
            symbol_guard.entity_name('void (__cdecl*__cdecl leaked_callback(void))(int)'),
            'leaked_callback')

    def test_ignores_sanitizer_instrumentation(self):
        listing = ('0000000000000000 C ___asan_globals_registered\n'
                   '0000000000000000 B __odr_asan_gen__ZN2bq8executorE\n'
                   '0000000000000000 B __odr_asan.bq_g_reparseDeferralEnabledDefault\n')

        self.assertEqual(symbol_guard.problems(listing, toolchain='gcc'), [])

    def test_ignores_the_symbols_that_the_linker_defines_in_a_shared_library(self):
        listing = ('0000000000203000 B __bss_start\n'
                   '0000000000203000 D _edata\n'
                   '0000000000203008 B _end\n'
                   '0000000000001000 T _init\n'
                   '0000000000001010 T _fini\n')

        self.assertEqual(symbol_guard.problems(listing, toolchain='clang'), [])

    def test_prints_the_rename_line_for_a_missed_expat_symbol(self):
        library = ('xmlparse.o:\n'
                   '0000000000000000 T bq_XML_Parse\n'
                   '0000000000000000 T XML_SetNewHandler\n'
                   '0000000000000000 T leaked_helper\n')
        expat = ('xmlparse.o:\n'
                 '0000000000000000 T bq_XML_Parse\n'
                 '0000000000000000 T XML_SetNewHandler\n')

        problems = symbol_guard.problems(library, toolchain='gcc', expat_listing=expat)

        self.assertEqual(len(problems), 2)
        self.assertIn('Expat', problems[0])
        self.assertIn('#define XML_SetNewHandler bq_XML_SetNewHandler', problems[0])
        self.assertIn('src/glue/expat_rename.h', problems[0])
        self.assertNotIn('#define', problems[1])


# Written from the COFF format and dumpbin docs; not checked against a real dumpbin.
DUMPBIN_LISTING = '''
Dump of file bin\\msvc-release\\lib\\barraquito.lib

File Type: LIBRARY

COFF SYMBOL TABLE
000 01047A3B ABS    notype       Static       | @comp.id
001 80010190 ABS    notype       Static       | @feat.00
002 00000000 SECT1  notype       Static       | .drectve
    Section length   2F, #relocs    0, #linenums    0, checksum        0
008 00000000 SECT3  notype       Static       | .text$mn
    Section length   2C, #relocs    1, #linenums    0, checksum 3AF5C7E1
009 00000000 SECT3  notype ()    External     | ?mux_base@xml@format@bq@@YAAEBVbase@mux@23@XZ \
(class bq::format::mux::base const & __cdecl bq::format::xml::mux_base(void))
00A 00000000 SECT4  notype       Static       | .text$mn
    Section length   10, #relocs    0, #linenums    0, checksum 1C2B3A4D, selection    1 (no \
duplicates)
00B 00000000 SECT4  notype ()    External     | ?leaked_helper@@YAHH@Z (int __cdecl \
leaked_helper(int))
00C 00000000 SECT5  notype       Static       | .text$mn
    Section length   10, #relocs    0, #linenums    0, checksum 2D3C4B5E, selection    2 (pick any)
00D 00000000 SECT5  notype ()    External     | ??1?$vector@HV?$allocator@H@std@@@std@@QEAA@XZ \
(public: __cdecl std::vector<int,class std::allocator<int> >::~vector<int,class \
std::allocator<int> >(void))
00E 00000000 UNDEF  notype ()    External     | XML_ParserCreate
00F 00000000 SECTA  notype       Static       | .data
    Section length    8, #relocs    0, #linenums    0, checksum        0
010 00000000 SECTA  notype       External     | XML_LeakedGlobal
011 00000000 SECTA  notype       External     | bq_XML_Parse
012 00000000 SECT3  notype       WeakExternal | ?weak_helper@@YAXXZ (void __cdecl weak_helper(void))
    Default index        9 Alias record

COFF SYMBOL TABLE
000 01047A3B ABS    notype       Static       | @comp.id
001 00000000 SECT4  notype       Static       | .rdata
    Section length    8, #relocs    0, #linenums    0, checksum        0
002 00000000 SECT4  notype       External     | ?vftable_owner@@3HA (int vftable_owner)

  Summary

          2F .drectve
'''


class DumpbinTest(unittest.TestCase):
    def test_reports_strong_external_symbols_and_ignores_pick_any_comdats(self):
        problems = symbol_guard.problems(DUMPBIN_LISTING, toolchain='msvc',
                                         expat_listing=DUMPBIN_LISTING)

        self.assertEqual(len(problems), 3)
        self.assertIn('int __cdecl leaked_helper(int)', problems[0])
        self.assertIn('#define XML_LeakedGlobal bq_XML_LeakedGlobal', problems[1])
        self.assertIn('int vftable_owner', problems[2])


@unittest.skipUnless(shutil.which('g++') and shutil.which('ar') and shutil.which('nm'),
                     'needs g++, ar and nm')
class GnuLibraryTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def archive(self, name, source, language='c++'):
        source_path = self.root / f'{name}.src'
        source_path.write_text(source)
        object_path = self.root / f'{name}.o'
        subprocess.run(['g++', '-x', language, '-c', '-O2', str(source_path), '-o',
                        str(object_path)], check=True)
        library = self.root / f'lib{name}.a'
        subprocess.run(['ar', 'rcs', str(library), str(object_path)], check=True)
        return library, object_path

    def test_a_deliberately_leaked_symbol_fails_the_library(self):
        expat, expat_object = self.archive('expat', 'int bq_XML_Parse() { return 1; }\n'
                                                    'int XML_SetNewHandler() { return 2; }\n', 'c')
        library, _ = self.archive('barraquito', '''
            #include <vector>
            namespace bq { int answer() { return std::vector<int>{42}.back(); } }
            int leaked_helper(int value) { return value + 1; }
        ''')

        leaked = (symbol_guard.check(library, 'gcc') +
                  symbol_guard.check(expat, 'gcc', expat_objects=[expat_object]))

        self.assertEqual(len(leaked), 2)
        self.assertIn('leaked_helper(int)', leaked[0])
        self.assertIn('#define XML_SetNewHandler bq_XML_SetNewHandler', leaked[1])


    def test_a_shared_library_is_judged_by_its_exports_only(self):
        source_path = self.root / 'shared.cpp'
        source_path.write_text('''
            namespace bq { [[gnu::visibility("default")]] int answer() { return 42; } }
            int hidden_helper(int value) { return value + 1; }
            [[gnu::visibility("default")]] int leaked_helper(int value) { return value + 2; }
        ''')
        library = self.root / 'libbarraquito.so.0.1'
        subprocess.run(['g++', '-shared', '-fPIC', '-fvisibility=hidden', '-O2', str(source_path),
                        '-o', str(library)], check=True)

        leaked = symbol_guard.check(library, 'gcc')

        self.assertEqual(len(leaked), 1)
        self.assertIn('leaked_helper(int)', leaked[0])


# Written from the dumpbin /EXPORTS docs; not checked against a real dumpbin.
DUMPBIN_EXPORTS = '''
Dump of file bin\\msvc-release-shared\\lib\\barraquito.dll

File Type: DLL

  Section contains the following exports for barraquito.dll

    00000000 characteristics
    FFFFFFFF time date stamp
        0.00 version
           1 ordinal base
           4 number of functions
           4 number of names

    ordinal hint RVA      name

          1    0 00001000 ??_7event_handler@detail@xml@format@bq@@6B@ = \
??_7event_handler@detail@xml@format@bq@@6B@ (const \
bq::format::xml::detail::event_handler::`vftable')
          2    1 00001010 ?leaked_helper@@YAHH@Z = ?leaked_helper@@YAHH@Z (int __cdecl \
leaked_helper(int))
          3    2 00001020 ?mux_base@xml@format@bq@@YAAEBVbase@mux@23@XZ = \
?mux_base@xml@format@bq@@YAAEBVbase@mux@23@XZ (class bq::format::mux::base const & __cdecl \
bq::format::xml::mux_base(void))
          4    3 00001030 bq_boost_108300 = bq_boost_108300

  Summary

        1000 .data
'''


class DumpbinExportsTest(unittest.TestCase):
    def test_reports_dll_exports_outside_barraquito_namespaces(self):
        problems = symbol_guard.problems(DUMPBIN_EXPORTS, toolchain='msvc', shared=True)

        self.assertEqual(len(problems), 1)
        self.assertIn('int __cdecl leaked_helper(int)', problems[0])


if __name__ == '__main__':
    unittest.main()
