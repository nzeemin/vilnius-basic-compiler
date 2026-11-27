
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#include <Windows.h>
#include <direct.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <unistd.h>
#endif

#include <cstdio>
#include <iostream>
#include <iomanip>
#include <fstream>
#include <string>
#include <cstring>
#include <vector>
#include <algorithm>
#include <assert.h>

typedef std::string string;

bool g_verbose = false;  // Verbose mode
int  g_failedtests = 0;
int  g_failedmactodo = 0;   // Failed because the .MAC file has TODOs in it
int  g_failedrttodo = 0;    // Failed because the runtime .MAC file has TODOs in it

#ifdef _MSC_VER
HANDLE g_hConsole;
#define TEXTATTRIBUTES_TITLE (FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY)
#define TEXTATTRIBUTES_NORMAL (FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE)
#define TEXTATTRIBUTES_WARNING (FOREGROUND_RED | FOREGROUND_GREEN)
#define TEXTATTRIBUTES_GOOD (FOREGROUND_GREEN)
#define TEXTATTRIBUTES_BAD (FOREGROUND_RED)
#define SetTextAttribute(ta) SetConsoleTextAttribute(g_hConsole, ta)
#define mkdir(dir) _mkdir(dir)
#else
#define SetTextAttribute(ta) {}
#define mkdir(dir) mkdir(dir, 0755)
#endif

#ifdef _MSC_VER
const char* TESTS_SUB_DIR = "tests";
const char* TESTS_TEMP_SUB_DIR = "tests.temp";  // Temporary folder for all the fenerated files
const char* COMPILER_PATH = "Debug\\vibasc.exe";
const char* MACROASSEMBLER_PATH = "x-tools\\macro11.exe";
const char* LINKER_PATH = "x-tools\\pclink11.exe";
const char* PATH_SEPARATOR = "\\";
#else
const char* TESTS_SUB_DIR = "tests/";
const char* TESTS_TEMP_SUB_DIR = "tests.temp";  // Temporary folder for all the fenerated files
const char* COMPILER_PATH = "../../vibasc";
const char* PATH_SEPARATOR = "/";
#endif

// Read a line, stripping a trailing CR so CRLF/CR/LF test files compare
// equal on any platform (ifstream does no EOL translation on Linux/macOS).
static std::istream& getlinecr(std::istream& is, string& line)
{
    std::getline(is, line);
    if (!line.empty() && line.back() == '\r')
        line.pop_back();
    return is;
}

#ifdef _MSC_VER
// Get all files by mask in the directory. Win32 specific method
void findallfiles_bymask(const string& dirname, const string& mask, std::vector<string>& result)
{
    string pattern(dirname);
    pattern.append("\\*").append(mask);
    WIN32_FIND_DATA data;
    HANDLE hFind;
    if ((hFind = FindFirstFile(pattern.c_str(), &data)) != INVALID_HANDLE_VALUE)
    {
        do
        {
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
                result.push_back(data.cFileName);
        } while (FindNextFile(hFind, &data) != 0);
        FindClose(hFind);
    }
}
#else
// Get all files by mask in the directory. POSIX method
void findallfiles_bymask(const string& dirname, const string& mask, std::vector<string>& result)
{
    DIR* dirp = opendir(dirname.c_str());
    struct dirent* dp;
    while ((dp = readdir(dirp)) != nullptr)
    {
        if (dp->d_type & DT_DIR)
            continue;

        string filename(dp->d_name);
        if (filename.size() < mask.size() ||
            0 != filename.compare(filename.size() - mask.size(), mask.size(), mask))
            continue;

        result.push_back(filename);
    }
    closedir(dirp);
}
#endif

#ifdef _MSC_VER
// Get first file by mask in the directory. Win32 specific method
string findfile_bymask(const string& dirname, const string& mask)
{
    string pattern(dirname);
    pattern.append("\\*").append(mask);
    WIN32_FIND_DATA data;
    HANDLE hFind;
    if ((hFind = FindFirstFile(pattern.c_str(), &data)) != INVALID_HANDLE_VALUE)
    {
        do
        {
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            {
                FindClose(hFind);
                return data.cFileName;
            }
        } while (FindNextFile(hFind, &data) != 0);
        FindClose(hFind);
    }
    return "";
}
#else
// Get first file by mask in the directory. POSIX method
string findfile_bymask(const string& dirname, const string& mask)
{
    DIR* dirp = opendir(dirname.c_str());
    struct dirent* dp;
    while ((dp = readdir(dirp)) != nullptr)
    {
        if (dp->d_type & DT_DIR)
            continue;

        string filename(dp->d_name);
        if (filename.size() < mask.size() ||
            0 != filename.compare(filename.size() - mask.size(), mask.size(), mask))
            continue;

        closedir(dirp);
        return filename;
    }
    closedir(dirp);
    return "";
}
#endif

void remove_file(const string& testdirpath, const string& filename)
{
    if (filename.empty())
        return;

    //std::cout << "Removing " << filename << std::endl;
    string fullpath = testdirpath + PATH_SEPARATOR + filename;
    if (0 != remove(fullpath.c_str()))
    {
        std::cout << "Failed to delete file " << filename << " : errno " << errno << std::endl;
        return;
    }
}

void remove_file_if_exists(const string& testdirpath, const string& filename)
{
    string filename2 = findfile_bymask(testdirpath, filename);
    if (filename2.empty())
        return;
    remove_file(testdirpath, filename);
}

void rename_file(const string& testdirpath, const string& filename, const string& filenamenew)
{
    if (filename.empty())
        return;

    //std::cout << "Renaming " << filename << " to " << filenamenew << std::endl;
    string fullpath = testdirpath + PATH_SEPARATOR + filename;
    string fullpathnew = testdirpath + PATH_SEPARATOR + filenamenew;
    if (0 != rename(fullpath.c_str(), fullpathnew.c_str()))
    {
        std::cout << "Failed to rename file " << filename << " to " << filenamenew << " : errno " << errno << std::endl;
        return;
    }
}

#ifdef _MSC_VER
void process_test_run(const string& workingdir, const string& modulename, const string& commandline, const string& outfilename)
{
    string outfilenamewithdir = workingdir + PATH_SEPARATOR + outfilename;
    SECURITY_ATTRIBUTES sa;  memset(&sa, 0, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hOutFile = ::CreateFile(
        outfilenamewithdir.c_str(),
        GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hOutFile == INVALID_HANDLE_VALUE)
    {
        std::cout << "Failed to open log file: error " << ::GetLastError() << std::endl;
        return;
    }

    string fullcommand = modulename + " " + commandline;
    char command[512];
    strcpy(command, fullcommand.c_str());

    STARTUPINFO si;  memset(&si, 0, sizeof(si));  si.cb = sizeof(si);
    si.hStdOutput = hOutFile;
    si.hStdError = hOutFile;
    si.dwFlags |= STARTF_USESTDHANDLES;
    PROCESS_INFORMATION pi;  memset(&pi, 0, sizeof(pi));
    if (!::CreateProcess(
        NULL, command, NULL, NULL, TRUE,
        CREATE_NO_WINDOW, NULL, workingdir.c_str(), &si, &pi))
    {
        std::cout << "Failed to run the process: error " << ::GetLastError() << std::endl;
        ::CloseHandle(hOutFile);
        return;
    }

    // Wait until child process exits
    ::WaitForSingleObject(pi.hProcess, INFINITE);

    // Close process and thread handles
    ::CloseHandle(pi.hProcess);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(hOutFile);
}
#else
void process_test_run(const string& workingdir, const string& modulename, const string& commandline, const string& outfilename)
{
    char bufcwd[PATH_MAX];
    if (getcwd(bufcwd, sizeof(bufcwd)) == nullptr)
    {
        std::cout << "Failed to get the current directory." << std::endl;
        return;
    }
    if (chdir(workingdir.c_str()) != 0)
    {
        std::cout << "Failed to change the directory to " << workingdir << std::endl;
        return;
    }

    string fullcommand = modulename + " " + commandline + " >" + outfilename + " 2>" + outfilename;
    //std::cout << "Running the test: " << fullcommand << std::endl;
    int result = std::system(fullcommand.c_str());
    if (result != 0)
    {
        std::cout << "Failed to run the test: result " << result << std::endl;
    }

    if (chdir(bufcwd) != 0)
        std::cout << "Failed to change the directory back to " << bufcwd << std::endl;
}
#endif

struct TestCase
{
    string options;                 // Compiler command line options: header OPTIONS = ...
    std::vector<string> source;     // BASIC program lines: section SOURCE
    std::vector<string> expected;   // Expected compiler output lines, non-empty: section OUTPUT
    std::vector<string> etalon;     // Etalon .MAC lines, stripped: section MAC EXPECTED
};

static string trim(const string& text)
{
    size_t first = text.find_first_not_of(" \t");
    if (first == string::npos)
        return "";
    size_t last = text.find_last_not_of(" \t\r");
    return text.substr(first, last - first + 1);
}

// Section name from the line "=== NAME ====...": the rest of the line after the name is ignored
static string get_section_name(const string& line)
{
    string name = line.substr(4);
    size_t pos = name.find(" =");
    if (pos != string::npos)
        name.erase(pos);
    while (!name.empty() && (name.back() == '=' || name.back() == ' '))
        name.pop_back();
    return name;
}

// Test file format: a header of "KEY = VALUE" lines, then named sections. A section starts
// with a line "=== NAME"; the rest of the line after the name is ignored.
// Header keys: OPTIONS. Sections: SOURCE (required), OUTPUT, MAC EXPECTED.
// Unknown key, unknown or repeated section is an error. Returns an error message, empty if fine.
static string parse_test_file(const string& path, TestCase& test)
{
    std::ifstream file(path);
    if (!file)
        return "cannot read the test file";

    enum { InHeader, InSource, InOutput, InMac } section = InHeader;
    bool hassource = false, hasoutput = false, hasmac = false;
    string line;
    while (getlinecr(file, line))
    {
        if (line.compare(0, 4, "=== ") == 0)
        {
            string name = get_section_name(line);
            bool* seen = nullptr;
            if (name == "SOURCE")
            {
                section = InSource;  seen = &hassource;
            }
            else if (name == "OUTPUT")
            {
                section = InOutput;  seen = &hasoutput;
            }
            else if (name == "MAC EXPECTED")
            {
                section = InMac;  seen = &hasmac;
            }
            else
                return "unknown section " + name;
            if (*seen)
                return "section " + name + " is repeated";
            *seen = true;
            continue;
        }
        switch (section)
        {
        case InHeader:
            {
                if (trim(line).empty())
                    break;
                size_t equal = line.find('=');
                if (equal == string::npos)
                    return "header line without '=': " + line;
                string key = trim(line.substr(0, equal));
                string value = trim(line.substr(equal + 1));
                if (key == "OPTIONS")
                    test.options = value;
                else
                    return "unknown header key " + key;
            }
            break;
        case InSource:
            test.source.push_back(line);
            break;
        case InOutput:
            if (!line.empty())
                test.expected.push_back(line);
            break;
        case InMac:
            {
                if (line.empty() || line[0] == ';')  // skip all empty lines and comment lines
                    break;
                size_t commentpos = line.find(";");
                if (commentpos != string::npos)  // remove end-of-line comment
                    line.erase(commentpos);
                while (line.size() > 0 && (line.back() == ' ' || line.back() == '\t'))  // trim end
                    line.pop_back();
                test.etalon.push_back(line);
            }
            break;
        }
    }
    if (!hassource)
        return "no SOURCE section";
    return "";
}

void process_test(const string& testfilename)
{
    size_t dotpos = testfilename.find_last_of('.');
    assert(dotpos != string::npos);
    string testname = testfilename.substr(0, dotpos);

    SetTextAttribute(TEXTATTRIBUTES_NORMAL);
    std::cout << std::left << std::setw(24) << testname << "\t";
    SetTextAttribute(TEXTATTRIBUTES_WARNING);
    
    // make test directory
    string testdirpath = string(TESTS_TEMP_SUB_DIR) + PATH_SEPARATOR + testname;
    mkdir(testdirpath.c_str());

    string basicfilename = testname + ".ASC";
    remove_file_if_exists(testdirpath, basicfilename);
    string macfilename = testname + ".MAC";
    remove_file_if_exists(testdirpath, macfilename);
    string macetalonfilename = testname + ".MAC.etalon";
    remove_file_if_exists(testdirpath, macetalonfilename);
    string outfilename = testname + ".out";
    remove_file_if_exists(testdirpath, outfilename);

    // parse the test file
    TestCase test;
    string testfilepath = string(TESTS_SUB_DIR) + PATH_SEPARATOR + testfilename;
    string parseerror = parse_test_file(testfilepath, test);
    if (!parseerror.empty())
    {
        SetTextAttribute(TEXTATTRIBUTES_BAD);
        std::cout << "  FAILED: " << parseerror << std::endl;
        SetTextAttribute(TEXTATTRIBUTES_NORMAL);
        g_failedtests++;
        return;
    }
    string compilerparams(test.options);
    const std::vector<string>& errorlines = test.expected;
    const std::vector<string>& macetalontext = test.etalon;
    bool outhasanyerrors = false;
    for (const string& errorline : errorlines)
    {
        if (errorline.find("ERROR") == 0)
            outhasanyerrors = true;
    }

    // Copy the BASIC program lines
    string basicfilepath = testdirpath + PATH_SEPARATOR + testname + ".ASC";
    std::ofstream ofs(basicfilepath);
    //TODO: check for error
    for (const string& sourceline : test.source)
    {
        ofs.write(sourceline.data(), sourceline.size());
        ofs.put('\n');
    }
    ofs.flush();
    ofs.close();

    // save etalon .MAC file if we have one
    if (macetalontext.size() > 0)
    {
        std::ofstream ofsetalon(testdirpath + PATH_SEPARATOR + macetalonfilename);
        //TODO: check for error
        for (const auto& line : macetalontext)
        {
            ofsetalon << line << std::endl;
        }
        ofsetalon.close();
    }

    string line;

    // run the compiler
    string compilerpath(COMPILER_PATH);
    compilerparams.append(" ").append(testname + ".ASC");
    process_test_run(testdirpath, compilerpath, compilerparams, outfilename);

    std::vector<string> outlines;
    std::ifstream fsout(testdirpath + PATH_SEPARATOR + outfilename);
    //TODO: check for error
    while (getlinecr(fsout, line))
    {
        if (!line.empty())
            outlines.push_back(line);
    }
    fsout.close();

    bool outlinesdifferent = false;
    if (errorlines.size() != outlines.size())
    {
        outlinesdifferent = true;
    }
    else
    {
        for (size_t i = 0; i < errorlines.size(); i++)
        {
            if (errorlines[i] != outlines[i])
            {
                outlinesdifferent = true;
                break;
            }
        }
    }
    if (outlinesdifferent)
    {
        SetTextAttribute(TEXTATTRIBUTES_BAD);
        std::cout << "  FAILED: Out lines are different" << std::endl;
        SetTextAttribute(TEXTATTRIBUTES_NORMAL);
        g_failedtests++;
        return;
    }

    if (!errorlines.empty() && outhasanyerrors)  // have errors, so will be no .MAC file, test passed
    {
        SetTextAttribute(TEXTATTRIBUTES_GOOD);
        std::cout << "OK (compared output)";
        SetTextAttribute(TEXTATTRIBUTES_NORMAL);
        std::cout << std::endl;
        return;
    }

    // check if we have .MAC file
    string macfilename2 = findfile_bymask(testdirpath, macfilename);
    if (macfilename2.empty())
    {
        std::cout << "  FAILED: .MAC file not found" << std::endl;
        g_failedtests++;
        return;
    }

#ifdef _MSC_VER
    // Compile .MAC file with macro11.exe
    string assembleroutfilename = testname + ".outas";
    remove_file_if_exists(testdirpath, assembleroutfilename);
    {
        string assemblerpath(MACROASSEMBLER_PATH);
        string assemblerparams = testname + ".MAC -l " + testname + ".lst -o " + testname + ".obj -rt11";
        process_test_run(testdirpath, assemblerpath, assemblerparams, assembleroutfilename);
    }

    // Read .outas file to check if we have any errors/warnings
    {
        std::ifstream fsoutas(testdirpath + PATH_SEPARATOR + assembleroutfilename);
        while (getlinecr(fsoutas, line))
        {
            if (line.empty())  // skip empty lines
                continue;

            std::cout << "  FAILED: assembler output file contains ERRORs or WARNINGs" << std::endl;
            g_failedtests++;
            return;
        }
    }

    // Compile runtime file VIBAS.MAC with macro11.exe
    string assembleroutfile2name = testname + ".outasrt";
    remove_file_if_exists(testdirpath, assembleroutfile2name);
    {
        string assemblerpath(MACROASSEMBLER_PATH);
        string assemblerparams = "VIBAS.MAC -l VIBAS.lst -o VIBAS.obj -rt11";
        process_test_run(testdirpath, assemblerpath, assemblerparams, assembleroutfile2name);
    }

    // Read .outasrt file to check if we have any errors/warnings
    {
        std::ifstream fsoutas2(testdirpath + PATH_SEPARATOR + assembleroutfile2name);
        while (getlinecr(fsoutas2, line))
        {
            if (line.empty())  // skip empty lines
                continue;

            std::cout << "  FAILED: assembler output file for runtime contains ERRORs or WARNINGs" << std::endl;
            g_failedtests++;
            return;
        }
    }

    // Link the object files with pclink11.exe
    string linkeroutfilename = testname + ".outln";
    remove_file_if_exists(testdirpath, linkeroutfilename);
    {
        string linkerpath(LINKER_PATH);
        string linkerparams = testname + ".obj VIBAS.obj -EXECUTE:" + testname.substr(0, 4) + ".SAV";
        process_test_run(testdirpath, linkerpath, linkerparams, linkeroutfilename);
    }

    // Read .outln file to check if we have any errors/warnings
    {
        std::ifstream fsoutln(testdirpath + PATH_SEPARATOR + linkeroutfilename);
        while (getlinecr(fsoutln, line))
        {
            if (line.empty())  // skip empty lines
                continue;

            if (line.find("Undefined globals:") != string::npos)
            {
                std::cout << "  FAILED: linker found Undefined globals" << std::endl;
                g_failedtests++;
                return;
            }
        }
    }
#endif

    // read .MAC file and check if we have TODOs there
    bool machastodos = false;
    std::ifstream fsmac(testdirpath + PATH_SEPARATOR + macfilename);
    //TODO: check for error
    std::vector<string> mactext;
    while (getlinecr(fsmac, line))
    {
        if (line.empty())  // skip empty lines
            continue;
        if (line.find("TODO") != string::npos)
            machastodos = true;
        if (line[0] == ';')
            continue;  // skip comment lines
        size_t commentpos = line.find(";");
        if (commentpos != string::npos)  // remove end-of-line comment
            line.erase(commentpos);
        while (line.size() > 0 && (line.back() == ' ' || line.back() == '\t'))  // trim end
            line.pop_back();
        mactext.push_back(line);
    }
    fsmac.close();
    if (machastodos)
    {
        std::cout << "  FAILED: .MAC file contains TODOs" << std::endl;
        g_failedtests++;
        g_failedmactodo++;
        return;
    }

    // compare mactext to macetalontext
    if (macetalontext.size() > 0)
    {
        for (size_t linenum = 0; linenum < mactext.size(); linenum++)
        {
            if (linenum >= macetalontext.size())
            {
                std::cout << "  FAILED: .MAC file longer (" << mactext.size() << " lines) than etalon .MAC (" << macetalontext.size() << " lines)" << std::endl;
                g_failedtests++;
                return;
            }

            string line = mactext[linenum];

            if (line != macetalontext[linenum])
            {
                std::cout << "  FAILED: .MAC etalon file is different on line " << linenum + 1 << std::endl;
                g_failedtests++;
                return;
            }
        }
        if (mactext.size() < macetalontext.size())
        {
            std::cout << "  FAILED: .MAC file shorter (" << mactext.size() << " lines) than etalon .MAC (" << macetalontext.size() << " lines)" << std::endl;
            g_failedtests++;
            return;
        }
    }

    // Read VIBAS.MAC and check for TODOs
    std::ifstream fsrt(testdirpath + PATH_SEPARATOR + "VIBAS.MAC");
    bool rthastodos = false;
    while (getlinecr(fsrt, line))
    {
        if (line.empty())  // skip empty lines
            continue;
        if (line.find("TODO") != string::npos)
            rthastodos = true;
    }
    fsrt.close();
    if (rthastodos)
    {
        SetTextAttribute(TEXTATTRIBUTES_NORMAL);
        std::cout << "  FAILED: Runtime .MAC file contains TODOs" << std::endl;
        g_failedtests++;
        g_failedrttodo++;
        return;
    }

    SetTextAttribute(TEXTATTRIBUTES_GOOD);
    std::cout << "OK";
    SetTextAttribute(TEXTATTRIBUTES_NORMAL);
    std::cout << std::endl;
}

void parse_commandline(int argc, char* argv[])
{
    for (int argi = 1; argi < argc; argi++)
    {
        const char* arg = argv[argi];
        if (arg[0] == '\\' || arg[0] == '-')
        {
            string option = arg + 1;
            if (option == "v" || option == "verbose")
                g_verbose = true;
            else
            {
                std::cout << "Unknown option: " << option << std::endl;
            }
        }
    }
}

int main(int argc, char* argv[])
{
    // Show title message
#ifdef _MSC_VER
    g_hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
#endif
    SetTextAttribute(TEXTATTRIBUTES_TITLE);
    std::cout << "TestRunner utility for VIBASC project" << std::endl;
    SetTextAttribute(TEXTATTRIBUTES_NORMAL);

    // Parse command line
    parse_commandline(argc, argv);

    // Collect list of test cases
    std::vector<string> testfilenames;
    findallfiles_bymask(TESTS_SUB_DIR, ".test", testfilenames);

    std::sort(testfilenames.begin(), testfilenames.end());

    // Run all the test cases
    for (string& testfilename : testfilenames)
    {
        process_test(testfilename);
    }

    int passedtests = testfilenames.size() - g_failedtests;

    SetTextAttribute(TEXTATTRIBUTES_TITLE);
    std::cout << "TOTAL tests executed: " << testfilenames.size();
    std::cout << ", passed: " << passedtests;
    if (g_failedtests > 0)
    {
        std::cout << ", failed: " << g_failedtests;

        // Tell apart the tests failed on a not implemented feature from the real failures.
        // At least one of the three counters is non-zero here, so the brackets are not empty.
        int failedreal = g_failedtests - g_failedmactodo - g_failedrttodo;
        const char* sep = "";
        std::cout << " (";
        if (failedreal > 0)
        {
            std::cout << "FAILED: " << failedreal;  sep = ", ";
        }
        if (g_failedmactodo > 0)
        {
            std::cout << sep << ".MAC TODO: " << g_failedmactodo;  sep = ", ";
        }
        if (g_failedrttodo > 0)
            std::cout << sep << "Runtime TODO: " << g_failedrttodo;
        std::cout << ")";
    }
    std::cout << std::endl;
    SetTextAttribute(TEXTATTRIBUTES_NORMAL);

    return 0;
}
