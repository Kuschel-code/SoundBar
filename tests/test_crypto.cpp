#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "sb/base64.hpp"
#include "sb/minisign.hpp"
#include "sb/sha256.hpp"

namespace fs = std::filesystem;

namespace {
std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(static_cast<bool>(in), p.string());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
const fs::path data_dir = SB_TEST_DATA_DIR;
}  // namespace

TEST_CASE("SHA-256: test vectors from FIPS 180-4") {
    CHECK(sb::sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sb::sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sb::sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    sb::Sha256 s;
    const std::string chunk(1000, 'a');
    for (int i = 0; i < 1000; ++i) s.update(chunk);  // one million 'a' in chunks
    CHECK(sb::to_hex(s.finish()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("SHA-256 of a file") {
    const auto h = sb::sha256_file_hex(data_dir / "hello.txt");
    REQUIRE(h.has_value());
    CHECK(*h == sb::sha256_hex(read(data_dir / "hello.txt")));
    CHECK_FALSE(sb::sha256_file_hex(data_dir / "does-not-exist").has_value());
}

TEST_CASE("Base64 round trip") {
    for (const std::string s : {"", "M", "Ma", "Man", "SoundBar test data\n"}) {
        const auto enc = sb::base64_encode(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
        const auto dec = sb::base64_decode(enc);
        REQUIRE(dec.has_value());
        CHECK(std::string(dec->begin(), dec->end()) == s);
    }
    CHECK(sb::base64_encode(reinterpret_cast<const std::uint8_t*>("Ma"), 2) == "TWE=");
    CHECK_FALSE(sb::base64_decode("TW=E").has_value());
    CHECK_FALSE(sb::base64_decode("T").has_value());
    CHECK_FALSE(sb::base64_decode("TWF$").has_value());
}

TEST_CASE("BLAKE2b-512 (Monocypher)") {
    const auto h = sb::blake2b_512("abc", 3);
    CHECK(sb::to_hex(h.data(), h.size()) ==
          "ba80a53f981c4d0d6a2797b69f12f6e94c212f14685ac4b74b12bb6fdbffa2d1"
          "7d87c5392aab792dc252d5de4533cc9518d38aa8dbf1925ab92386edd4009923");
}

TEST_CASE("minisign: valid signatures") {
    const auto key = sb::MinisignPublicKey::parse(read(data_dir / "test.pub"));
    REQUIRE(key.has_value());
    CHECK(key->key_id_hex() == "315242444E554F53");
    const std::string hello = read(data_dir / "hello.txt");

    const auto sig = sb::MinisignSignature::parse(read(data_dir / "hello.txt.minisig"));
    REQUIRE(sig.has_value());
    CHECK(sig->prehashed);
    CHECK(sig->trusted_comment == "timestamp:1764936000\tfile:hello.txt\thashed");
    CHECK(sb::minisign_verify(*key, *sig, hello.data(), hello.size()) == sb::VerifyStatus::ok);
    CHECK(sb::minisign_verify_file(*key, *sig, data_dir / "hello.txt") == sb::VerifyStatus::ok);

    const auto legacy = sb::MinisignSignature::parse(read(data_dir / "hello-legacy.txt.minisig"));
    REQUIRE(legacy.has_value());
    CHECK_FALSE(legacy->prehashed);
    CHECK(sb::minisign_verify(*key, *legacy, hello.data(), hello.size()) == sb::VerifyStatus::legacy_not_allowed);
    CHECK(sb::minisign_verify(*key, *legacy, hello.data(), hello.size(), false) == sb::VerifyStatus::ok);
}

TEST_CASE("minisign: tampering is detected") {
    const auto key = sb::MinisignPublicKey::parse(read(data_dir / "test.pub"));
    REQUIRE(key.has_value());
    std::string hello = read(data_dir / "hello.txt");
    auto sig = sb::MinisignSignature::parse(read(data_dir / "hello.txt.minisig"));
    REQUIRE(sig.has_value());

    std::string changed = hello;
    changed[0] = 'k';
    CHECK(sb::minisign_verify(*key, *sig, changed.data(), changed.size()) == sb::VerifyStatus::bad_signature);

    auto comment = *sig;
    comment.trusted_comment += " x";
    CHECK(sb::minisign_verify(*key, comment, hello.data(), hello.size()) == sb::VerifyStatus::bad_trusted_comment);

    auto other = *key;
    other.key_id[0] ^= 1;
    CHECK(sb::minisign_verify(other, *sig, hello.data(), hello.size()) == sb::VerifyStatus::wrong_key);

    auto forged = *key;
    forged.key[5] ^= 1;
    CHECK(sb::minisign_verify(forged, *sig, hello.data(), hello.size()) == sb::VerifyStatus::bad_signature);

    CHECK_FALSE(sb::MinisignSignature::parse("untrusted comment: x\nbroken\n").has_value());
    CHECK_FALSE(sb::MinisignPublicKey::parse("untrusted comment: x\nAAAA\n").has_value());
}
