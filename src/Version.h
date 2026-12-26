#pragma once
// The build shown in the title bar and by --version (see PENZENE_BUILD in CMakeLists.txt). Defined
// in its own file: it changes with every commit, and only that file should recompile.
extern const char* const penzeneBuild;
