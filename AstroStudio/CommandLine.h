#pragma once

#include <string>
#include <vector>

// The program started to export charts (ExportJob.h says what can be asked): no window, the files are written and the program
// ends. What it does is said on the console it was started from (if any) - "wrote ...", and what went wrong on the error output.
// The program's own settings (aspect orbs, wheel options and colours, midpoint options, the zodiac, Part of Fortune) are used
// unless the command says otherwise; nothing is saved to them.
namespace CommandLine {
	// whether the arguments ask for this rather than for the program's windows
	bool IsCommand(std::vector<std::wstring> const& args);
	// does it; the exit code: 0 everything was written, 1 something couldn't be, 2 the command was wrong
	int Run(std::vector<std::wstring> const& args);
}
