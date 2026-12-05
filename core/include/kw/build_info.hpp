#pragma once
// Versionen und eingebauter Release-Schlüssel (aus version.json und keys/ beim Bauen).

namespace kw {

struct BuildInfo {
    const char* version;          // KlangWerk (SemVer)
    const char* driver_version;   // kwaudio.sys
    int control_protocol;         // Version des Steuerprotokolls
    int module_abi;               // Version der Modul-Schnittstelle (KW_MODULE_ABI)
    const char* release_pubkey;   // minisign-Schlüssel (Base64-Zeile), leer = keiner eingebaut
};

const BuildInfo& build_info();

}  // namespace kw
