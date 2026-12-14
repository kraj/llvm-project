"""Check that enums with a 128bit integer type are supported."""

import lldb
from lldbsuite.test.decorators import *
from lldbsuite.test.lldbtest import *
import lldbsuite.test.lldbutil as lldbutil


class CPPEnumInt128TestCase(TestBase):
    SHARED_BUILD_TESTCASE = False

    def check_signed(self, ty: lldb.SBType, expected):
        self.assertTrue(ty.IsValid())
        self.assertEqual(
            {i.GetName(): i.GetValueAsSigned() for i in ty.GetEnumMembers()}, expected
        )

    def check_unsigned(self, ty: lldb.SBType, expected):
        self.assertTrue(ty.IsValid())
        self.assertEqual(
            {i.GetName(): i.GetValueAsUnsigned() for i in ty.GetEnumMembers()}, expected
        )

    def test(self):
        self.build()
        lldbutil.run_to_source_breakpoint(
            self, "// break here", lldb.SBFileSpec("main.cpp")
        )

        self.expect_var_path("fi", value="S_Whatever")
        self.expect_var_path("f_mess", value="-1208925819614629174706177")
        self.expect_var_path("si", value="Something")
        self.expect_var_path("s_mess", value="1267650600228229401496703206610")
        self.expect_var_path("flags", value="F_Bit60 | F_Bit61 | F_Bit128 | 0xabcd")

        self.expect_var_path("bf.pad", value="-1")
        self.expect_var_path("bf.s_match", value="S_Bit80")
        self.expect_var_path("bf.s_neg", value="-36893488147419103233")
        self.expect_var_path("bf.u_match", value="Something")
        self.expect_var_path("bf.u_mess", value="1267650600228229401496703206610")
        self.expect_var_path("bf.f_msb", value="F_Bit60 | F_Bit80")
        self.expect_var_path("bf.f_rem", value="F_Bit61 | F_Bit80 | 0x42")
        self.expect_var_path("bf.f_zero", value="0x0")
