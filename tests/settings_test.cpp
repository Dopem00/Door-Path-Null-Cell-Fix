// Door Path Null Cell Fix - SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE and NOTICE)
//
// Runs the DoorPathNullCellFix.ini reader (src/Settings.h) without the game. Build and run:
//     cl /std:c++latest /EHsc /W4 /nologo tests\settings_test.cpp /Fe:settings_test.exe && settings_test.exe
#include "../src/Settings.h"

#include <cstdio>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <string>

namespace
{
	int g_failed = 0;
	int g_passed = 0;

	void Expect(bool a_ok, const std::string& a_what)
	{
		if (a_ok) {
			++g_passed;
		} else {
			++g_failed;
			std::printf("FAIL: %s\n", a_what.c_str());
		}
	}

	dpncf::Settings Read(const char* a_text)
	{
		std::istringstream in(a_text);
		return dpncf::ReadSettings(in);
	}
}

int main()
{
	const dpncf::Settings defaults;
	Expect(defaults.notify, "defaults: notice on");
	Expect(Read("").notify, "empty file: defaults");
	Expect(!Read("[Notice]\r\nbNotify=false\r\n").notify, "section, CRLF: read");
	Expect(!Read("  bnotify = 0 ; off\n").notify, "case, spaces, comment, 0");
	Expect(Read("bNotify=yes\n").notify, "a value not understood keeps the default");
	Expect(Read("; bNotify=false\nsomething=else\nbNotify\n").notify, "commented key, unknown key, no '=': defaults");
	Expect(Read("bNotify=FALSE\nbNotify=true\n").notify, "the last line wins");
	// the repo's sample ini (not in the download since 1.1.0 round 2): the default, on, so copying it changes nothing
	{
		std::ifstream in(std::filesystem::path(__FILE__).parent_path() / ".." / "DoorPathNullCellFix.ini");
		Expect(static_cast<bool>(in), "the sample ini is there");
		Expect(dpncf::ReadSettings(in).notify, "the sample ini: bNotify=true");
	}
	std::printf("%d passed, %d failed\n", g_passed, g_failed);
	return g_failed == 0 ? 0 : 1;
}
