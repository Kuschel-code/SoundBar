// Plattformteil für Linux/macOS (Tests und Werkzeuge): dlopen, posix_spawn, /dev/urandom. Kein HTTP.
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fstream>

#include <dlfcn.h>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "kw/platform.hpp"

extern char** environ;

namespace kw {
namespace {

class PosixModule : public LoadedModule {
public:
    explicit PosixModule(void* handle) : handle_(handle) {}
    ~PosixModule() override {
        if (handle_ != nullptr) dlclose(handle_);
    }
    void* symbol(const char* name) override { return dlsym(handle_, name); }

private:
    void* handle_;
};

class PosixLoader : public ModuleLoader {
public:
    std::unique_ptr<LoadedModule> load(const std::filesystem::path& file, std::string& error) override {
        void* h = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (h == nullptr) {
            const char* e = dlerror();
            error = e != nullptr ? e : "dlopen fehlgeschlagen";
            return nullptr;
        }
        return std::make_unique<PosixModule>(h);
    }
};

int decode_status(int status) {
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
}

class PosixProcess : public Process {
public:
    explicit PosixProcess(pid_t pid) : pid_(pid) {}
    ~PosixProcess() override { terminate(); }

    bool running() override {
        if (code_) return false;
        int status = 0;
        const pid_t r = waitpid(pid_, &status, WNOHANG);
        if (r == 0) return true;
        code_ = r == pid_ ? decode_status(status) : -1;
        return false;
    }

    std::optional<int> exit_code() override {
        running();
        return code_;
    }

    void terminate() override {
        if (code_ || !running()) return;
        kill(pid_, SIGTERM);
        int status = 0;
        if (waitpid(pid_, &status, 0) == pid_) code_ = decode_status(status);
        else code_ = -1;
    }

private:
    pid_t pid_;
    std::optional<int> code_;
};

class PosixLauncher : public ProcessLauncher {
public:
    std::unique_ptr<Process> start(const std::filesystem::path& exe, const std::vector<std::string>& args,
                                   const EnvVars& env, std::string& error) override {
        std::vector<std::string> argv_s{exe.string()};
        argv_s.insert(argv_s.end(), args.begin(), args.end());
        std::vector<char*> argv;
        for (auto& s : argv_s) argv.push_back(s.data());
        argv.push_back(nullptr);

        std::vector<std::string> env_s;
        for (char** e = environ; e != nullptr && *e != nullptr; ++e) {
            const std::string kv(*e);
            const std::string key = kv.substr(0, kv.find('='));
            bool overridden = false;
            for (const auto& [k, v] : env) overridden = overridden || k == key;
            if (!overridden) env_s.push_back(kv);
        }
        for (const auto& [k, v] : env) env_s.push_back(k + "=" + v);
        std::vector<char*> envp;
        for (auto& s : env_s) envp.push_back(s.data());
        envp.push_back(nullptr);

        pid_t pid = 0;
        const int rc = posix_spawn(&pid, exe.c_str(), nullptr, nullptr, argv.data(), envp.data());
        if (rc != 0) {
            error = std::strerror(rc);
            return nullptr;
        }
        return std::make_unique<PosixProcess>(pid);
    }
};

}  // namespace

std::unique_ptr<ModuleLoader> make_native_module_loader() { return std::make_unique<PosixLoader>(); }
std::unique_ptr<ProcessLauncher> make_native_process_launcher() { return std::make_unique<PosixLauncher>(); }
std::unique_ptr<HttpClient> make_native_http_client() { return nullptr; }

bool secure_random(void* buf, std::size_t size) {
    std::ifstream in("/dev/urandom", std::ios::binary);
    if (!in) return false;
    in.read(static_cast<char*>(buf), static_cast<std::streamsize>(size));
    return static_cast<std::size_t>(in.gcount()) == size;
}

}  // namespace kw
