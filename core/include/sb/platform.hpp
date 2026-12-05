#pragma once
// Platform interfaces for AppHost and the catalog client. Windows: LoadLibrary, CreateProcess with
// job object, WinHTTP. Linux (tests/tools only): dlopen, posix_spawn, no HTTP.

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sb {

class LoadedModule {
public:
    virtual ~LoadedModule() = default;
    virtual void* symbol(const char* name) = 0;
};

class ModuleLoader {
public:
    virtual ~ModuleLoader() = default;
    virtual std::unique_ptr<LoadedModule> load(const std::filesystem::path& file, std::string& error) = 0;
};

class Process {
public:
    virtual ~Process() = default;
    virtual bool running() = 0;
    virtual std::optional<int> exit_code() = 0;
    virtual void terminate() = 0;
};

using EnvVars = std::vector<std::pair<std::string, std::string>>;

class ProcessLauncher {
public:
    virtual ~ProcessLauncher() = default;
    virtual std::unique_ptr<Process> start(const std::filesystem::path& exe, const std::vector<std::string>& args,
                                           const EnvVars& env, std::string& error) = 0;
};

struct HttpResponse {
    int status = 0;  // 0 = connection error
    std::string body;
    std::string error;
};

class HttpClient {
public:
    virtual ~HttpClient() = default;
    virtual HttpResponse get(const std::string& url) = 0;  // https only
    virtual bool download(const std::string& url, const std::filesystem::path& to, std::string& error) = 0;
};

std::unique_ptr<ModuleLoader> make_native_module_loader();
std::unique_ptr<ProcessLauncher> make_native_process_launcher();
std::unique_ptr<HttpClient> make_native_http_client();  // nullptr where there is none (Linux)
bool secure_random(void* buf, std::size_t size);         // randomness from the operating system

}  // namespace sb
