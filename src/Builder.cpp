#include "Builder.hpp"

#include <filesystem>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h> // GetModuleFileNameA; NOMINMAX is already defined by the MinGW C++ headers
#endif

#ifdef _WIN32
namespace {
/**
 * @brief Returns the directory that contains the running js_cmp executable.
 * @return The directory of the current executable, or the working directory if it cannot be resolved.
 */
std::filesystem::path executableDirectory() {
    std::string buffer(MAX_PATH, '\0');
    for (;;) {
        const DWORD length = ::GetModuleFileNameA(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return std::filesystem::current_path();
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    return std::filesystem::path(buffer).parent_path();
}

/**
 * @brief Finds the JS-CMP source tree by walking up from start until includes/types/JsAny.hpp is found.
 * @param start Directory to start the search from.
 * @return The repository root, or an empty path when no marker file is found.
 */
std::filesystem::path findRepositoryRoot(std::filesystem::path start) {
    while (!start.empty()) {
        if (std::filesystem::is_regular_file(start / "includes" / "types" / "JsAny.hpp")) {
            return start;
        }
        const std::filesystem::path parent = start.parent_path();
        if (parent == start) {
            break;
        }
        start = parent;
    }
    return {};
}

/**
 * @brief Quotes a path for cmd.exe when it contains characters the shell would split or interpret.
 * @param path Path to quote.
 * @return The path, quoted only when needed.
 * @note The path is rejected instead of quoted when it holds a control byte or a percent sign:
 * cmd.exe ends the line at a control byte and expands %VAR% even inside double quotes, so neither
 * can be neutralised; a double quote is rejected because it would end the argument.
 */
std::string quotePath(const std::filesystem::path& path) {
    const std::string value = path.string();
    for (const char character : value) {
        const unsigned char byte = static_cast<unsigned char>(character);
        if (byte < 0x20 || byte == 0x7F || character == '%') {
            throw std::runtime_error("Unsupported character in a path passed to the compiler: control bytes and '%' cannot be escaped for cmd.exe");
        }
    }
    if (value.find('"') != std::string::npos) {
        throw std::runtime_error("Path must not contain a double quote: " + value);
    }
    if (value.find_first_of(" &|<>^()") == std::string::npos) {
        return value;
    }
    return '"' + value + '"';
}

/**
 * @brief Returns the output file the compiler is asked to produce, with the .exe suffix MinGW needs.
 * @param options The options that hold the requested output name.
 * @return The output path, suffixed with .exe when it has no extension.
 */
std::filesystem::path outputArtifactPath(const Options& options) {
    std::filesystem::path outputPath = options.getOutputFilename();
    if (!outputPath.has_extension()) {
        outputPath += ".exe"; // MinGW appends .exe to an extension-less target; be explicit
    }
    return outputPath;
}

/**
 * @brief Builds the MinGW-w64 compiler command line for Windows.
 * @param options The options that describe the compiler, input and output.
 * @param inputFilename The emitted translation unit to compile.
 * @return A full compiler command line, ready for std::system.
 */
std::string getCompileCommand(const Options& options, const std::string& inputFilename) {
    const std::string customArgs = options.getCompilerArgs().empty() ? std::string(" -w -O3 -std=c++20 ") // -w to disable warnings, -O3 for optimization, -std=c++20 for C++20 standard
                                                                     : std::string(" -w -O3 -std=c++20 ") + options.getCompilerArgs();

    const std::filesystem::path executableDir = executableDirectory();
    const std::filesystem::path workingDir = std::filesystem::current_path();

    // The runtime headers are found from the executable location (build tree) or from the working
    // directory, so that js_cmp works from any directory without PWD or pkg-config.
    std::filesystem::path repositoryRoot = findRepositoryRoot(executableDir);
    if (repositoryRoot.empty()) {
        repositoryRoot = findRepositoryRoot(workingDir);
    }
    if (repositoryRoot.empty()) {
        repositoryRoot = workingDir;
    }

    const std::filesystem::path outputPath = outputArtifactPath(options);

    std::string command = quotePath(options.getCompiler()) + customArgs + quotePath(inputFilename) + " -o " + quotePath(outputPath);
    command += " -I" + quotePath(repositoryRoot / "includes");
    command += " -I" + quotePath(repositoryRoot / "submodules" / "SyntaxSmith" / "includes");
    command += " -I" + quotePath(repositoryRoot);

    // The import library sits next to js_cmp in the CMake build tree; also accept the conventional
    // build directories when js_cmp is started from the repository root.
    const std::vector<std::filesystem::path> candidates = {executableDir, workingDir, workingDir / "build", workingDir / "build-win"};
    std::vector<std::filesystem::path> libraryDirs;
    std::vector<std::string> libraryDirsSeen;
    for (const std::filesystem::path& candidate : candidates) {
        if (!std::filesystem::is_regular_file(candidate / "libjscmp.dll.a")) {
            continue;
        }
        std::error_code error;
        const std::filesystem::path canonical = std::filesystem::weakly_canonical(candidate, error);
        const std::string key = error ? candidate.string() : canonical.string();
        bool duplicate = false;
        for (const std::string& seen : libraryDirsSeen) {
            duplicate = duplicate || seen == key;
        }
        if (duplicate) {
            continue;
        }
        libraryDirsSeen.push_back(key);
        libraryDirs.push_back(candidate);
    }
    if (libraryDirs.empty()) {
        libraryDirs.push_back(executableDir);
    }
    for (const std::filesystem::path& libraryDir : libraryDirs) {
        command += " -L" + quotePath(libraryDir);
    }

    // _USE_MATH_DEFINES is required on MinGW: with -std=c++20 the strict ISO mode hides M_PI and
    // friends, which includes/global/global.hpp uses.
    // ICU 78 names its import libraries libicuuc.dll.a / libicuin.dll.a (there is no libicui18n).
    command += " -D_USE_MATH_DEFINES -ljscmp -licuuc -licuin -DBOOST_REGEX_NO_LIB";
    return command;
}
} // namespace
#endif

Builder::Builder(const Options& options) : options(options) {}

void Builder::build() {
    std::string content = read_all(this->options.getFilename());
    Lexer::Lexer lexer(content);
    std::vector<Lexer::Token> tokens = lexer.tokenize();

    Lexer::AST::Parser parser(tokens);
    std::vector<Lexer::AST::Stmt::Ptr> ast;
    try {
        while (!parser.isAtEnd()) {
            auto stmt = parser.parseStatement();
            ast.push_back(std::move(stmt));
        }
    } catch (const std::exception& e) {
        std::cerr << "\033[1;31mError: " << e.what() << "\033[0m\n";
        std::exit(1);
    }
    std::string program;
    try {
        Lexer::Opt::Optimizer optimizer(ast);
        program = optimizer.transpile();
    } catch (const std::exception& e) {
        std::cerr << "\033[1;31mError: " << e.what() << "\033[0m\n";
        std::exit(1);
    }
    if (this->options.getFlags() & OPTION_FLAG_PREPROCESS) {
        std::cout << program << '\n';
        return;
    }
    std::string inputFilename = this->options.getFilename() + std::string(".cpp");
    std::ofstream outputFile(inputFilename);
    outputFile << program;
    outputFile.close();

    std::cout << "Compiler Found: " << this->options.getCompiler() << '\n';
#ifdef _WIN32
    // Print the name the compiler is actually given (.exe applied), not the requested one
    std::cout << "Compiling " << this->options.getFilename() << " to " << outputArtifactPath(this->options).string() << '\n';
#else
    std::cout << "Compiling " << this->options.getFilename() << " to " << this->options.getOutputFilename() << '\n';
#endif
    compiling(inputFilename);
}

void Builder::compiling(const std::string& inputFilename) const {
#ifdef _WIN32
    const std::string command = getCompileCommand(this->options, inputFilename);
    std::cout << "Command: " << command << '\n';
#else
    std::string customArgs = this->options.getCompilerArgs().empty() ? std::string(" -w -O3 -std=c++20 ") // -w to disable warnings, -O3 for optimization, -std=c++20 for C++20 standard
                                                                     : std::string(" -w -O3 -std=c++20 ") + this->options.getCompilerArgs();
    std::string compiler = this->options.getCompiler();
    std::string outputFilename = options.getOutputFilename();
    // Add rpath based on platform to eliminate need for DYLD_LIBRARY_PATH/LD_LIBRARY_PATH
    std::string rpathFlag;
#ifdef __APPLE__
    rpathFlag = " -Wl,-rpath,@loader_path";
#else
    // For Linux, set multiple RPATH locations to ensure the library can be found
    // $ORIGIN refers to the directory containing the executable
    // . refers to the current working directory
    // ./ refers to the current working directory (alternative form)
    rpathFlag = " -Wl,-rpath,$ORIGIN -Wl,-rpath,. -Wl,-rpath,./ -Wl,--enable-new-dtags";
#endif

    // Build the compilation command with proper library and include paths
    std::string includePaths = "-Iincludes -Isubmodules/SyntaxSmith/includes";
    std::string libraryPaths = "-L./";

    // Add current working directory to library search path
    char* pwd = getenv("PWD");
    if (pwd) {
        libraryPaths += " -L" + std::string(pwd);
        includePaths += " -I" + std::string(pwd) + "/includes";
    }

    // Add build directory if different from current directory
    libraryPaths += " -L.";
    includePaths += " -I.";

    // For Linux, add common library locations
#ifndef __APPLE__
    libraryPaths += " -L/usr/local/lib -L/usr/lib -L/lib";
#endif

    std::string command = compiler + customArgs + inputFilename + std::string(" -o ") + outputFilename + " " + includePaths + " " + libraryPaths + " -ljscmp $(pkg-config --libs icu-uc icu-i18n) -DBOOST_REGEX_NO_LIB" + rpathFlag;
#endif

    const int status = std::system(command.c_str());
    if (status != 0) {
        // Let the compiler's own diagnostics through and fail the build instead of exiting 0
        throw std::runtime_error("Compilation failed (exit " + std::to_string(status) + "): " + command);
    }
}

std::string Builder::read_all(const std::string& filename) {

    std::string content;
    std::ifstream inputFile(filename);

    if (!inputFile.is_open()) {
        throw std::runtime_error("File not found: " + filename);
    }

    while (inputFile.good()) {
        std::string line;
        std::getline(inputFile, line);
        content += line + '\n';
    }
    inputFile.close();
    return content;
}