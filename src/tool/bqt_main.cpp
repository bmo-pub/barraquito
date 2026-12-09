#include "bqt.hpp"

#include <iostream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char** argv) {
#if defined(_WIN32)
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    std::vector<std::string> const arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    return bq::tool::run_bqt(arguments, std::cin, std::cout, std::cerr);
}
