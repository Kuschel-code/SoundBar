#pragma once
// Versions and the built-in release key (from version.json and keys/ at build time).

namespace sb {

struct BuildInfo {
    const char* version;          // SoundBar (SemVer)
    const char* driver_version;   // sbaudio.sys
    int control_protocol;         // control protocol version
    int module_abi;               // module interface version (SB_MODULE_ABI)
    const char* release_pubkey;   // minisign key (Base64 line), empty = none built in
};

const BuildInfo& build_info();

}  // namespace sb
