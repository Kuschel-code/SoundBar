#pragma once
// Errors of the core functions (file, format, signature, plan). Never on the real-time path.

#include <stdexcept>
#include <string>

namespace sb {

class Error : public std::runtime_error {
public:
    explicit Error(const std::string& what) : std::runtime_error(what) {}
};

}  // namespace sb
