#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "kw/base64.hpp"
#include "kw/minisign.hpp"
#include "kw/sha256.hpp"

namespace fs = std::filesystem;

namespace {
std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(static_cast<bool>(in), p.string());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
const fs::path data_dir = KW_TEST_DATA_DIR;
}  // namespace

TEST_CASE("SHA-256: Testvektoren aus FIPS 180-4") {
    CHECK(kw::sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(kw::sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(kw::sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    kw::Sha256 s;
    const std::string chunk(1000, 'a');
    for (int i = 0; i < 1000; ++i) s.update(chunk);  // eine Million 'a' in Stücken
    CHECK(kw::to_hex(s.finish()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("SHA-256 einer Datei") {
    const auto h = kw::sha256_file_hex(data_dir / "hello.txt");
    REQUIRE(h.has_value());
    CHECK(*h == kw::sha256_hex(read(data_dir / "hello.txt")));
    CHECK_FALSE(kw::sha256_file_hex(data_dir / "gibt-es-nicht").has_value());
}

TEST_CASE("Base64 hin und zurück") {
    for (const std::string s : {"", "M", "Ma", "Man", "KlangWerk Testdaten\n"}) {
        const auto enc = kw::base64_encode(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
        const auto dec = kw::base64_decode(enc);
        REQUIRE(dec.has_value());
        CHECK(std::string(dec->begin(), dec->end()) == s);
    }
    CHECK(kw::base64_encode(reinterpret_cast<const std::uint8_t*>("Ma"), 2) == "TWE=");
    CHECK_FALSE(kw::base64_decode("TW=E").has_value());
    CHECK_FALSE(kw::base64_decode("T").has_value());
    CHECK_FALSE(kw::base64_decode("TWF$").has_value());
}

TEST_CASE("BLAKE2b-512 (Monocypher)") {
    const auto h = kw::blake2b_512("abc", 3);
    CHECK(kw::to_hex(h.data(), h.size()) ==
          "ba80a53f981c4d0d6a2797b69f12f6e94c212f14685ac4b74b12bb6fdbffa2d1"
          "7d87c5392aab792dc252d5de4533cc9518d38aa8dbf1925ab92386edd4009923");
}

TEST_CASE("minisign: gültige Signaturen") {
    const auto key = kw::MinisignPublicKey::parse(read(data_dir / "test.pub"));
    REQUIRE(key.has_value());
    CHECK(key->key_id_hex() == "314B57474E414C4B");
    const std::string hello = read(data_dir / "hello.txt");

    const auto sig = kw::MinisignSignature::parse(read(data_dir / "hello.txt.minisig"));
    REQUIRE(sig.has_value());
    CHECK(sig->prehashed);
    CHECK(sig->trusted_comment == "timestamp:1764936000\tfile:hello.txt\thashed");
    CHECK(kw::minisign_verify(*key, *sig, hello.data(), hello.size()) == kw::VerifyStatus::ok);
    CHECK(kw::minisign_verify_file(*key, *sig, data_dir / "hello.txt") == kw::VerifyStatus::ok);

    const auto legacy = kw::MinisignSignature::parse(read(data_dir / "hello-legacy.txt.minisig"));
    REQUIRE(legacy.has_value());
    CHECK_FALSE(legacy->prehashed);
    CHECK(kw::minisign_verify(*key, *legacy, hello.data(), hello.size()) == kw::VerifyStatus::legacy_not_allowed);
    CHECK(kw::minisign_verify(*key, *legacy, hello.data(), hello.size(), false) == kw::VerifyStatus::ok);
}

TEST_CASE("minisign: Manipulationen werden erkannt") {
    const auto key = kw::MinisignPublicKey::parse(read(data_dir / "test.pub"));
    REQUIRE(key.has_value());
    std::string hello = read(data_dir / "hello.txt");
    auto sig = kw::MinisignSignature::parse(read(data_dir / "hello.txt.minisig"));
    REQUIRE(sig.has_value());

    std::string changed = hello;
    changed[0] = 'k';
    CHECK(kw::minisign_verify(*key, *sig, changed.data(), changed.size()) == kw::VerifyStatus::bad_signature);

    auto comment = *sig;
    comment.trusted_comment += " x";
    CHECK(kw::minisign_verify(*key, comment, hello.data(), hello.size()) == kw::VerifyStatus::bad_trusted_comment);

    auto other = *key;
    other.key_id[0] ^= 1;
    CHECK(kw::minisign_verify(other, *sig, hello.data(), hello.size()) == kw::VerifyStatus::wrong_key);

    auto forged = *key;
    forged.key[5] ^= 1;
    CHECK(kw::minisign_verify(forged, *sig, hello.data(), hello.size()) == kw::VerifyStatus::bad_signature);

    CHECK_FALSE(kw::MinisignSignature::parse("untrusted comment: x\nkaputt\n").has_value());
    CHECK_FALSE(kw::MinisignPublicKey::parse("untrusted comment: x\nAAAA\n").has_value());
}
