// A small JSON reader and writer: what both ends of the pipe and Discord's voice servers need, no more.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

struct Json {
    enum Kind { Null, Bool, Number, String, List, Object } kind = Null;
    bool b = false;
    double n = 0;
    std::string s;  // of a String, or a Number as it was written (snowflakes do not fit a double)
    std::vector<Json> list;
    std::vector<std::pair<std::string, Json>> fields;

    // False when the text is not one whole JSON value, or nests too deep.
    static bool parse(std::string_view text, Json& out);

    const Json& operator[](std::string_view key) const;
    bool has(std::string_view key) const { return (*this)[key].kind != Null; }
    // Readers that never fail: another kind of value gives the default.
    std::string str(std::string_view key, std::string_view other = "") const;
    double num(std::string_view key, double other = 0) const;
    int integer(std::string_view key, int other, int least, int most) const;
    bool flag(std::string_view key, bool other = false) const;
    std::string text() const { return kind == String || kind == Number ? s : std::string(); }
};

std::string quote(std::string_view s);

// Writes {"a":1,"b":"x"} field by field.
class Obj {
  public:
    Obj& s(std::string_view key, std::string_view value) { return raw(key, quote(value)); }
    Obj& i(std::string_view key, int64_t value) { return raw(key, std::to_string(value)); }
    Obj& f(std::string_view key, double value);
    Obj& b(std::string_view key, bool value) { return raw(key, value ? "true" : "false"); }
    Obj& raw(std::string_view key, std::string_view json);
    std::string done() const { return "{" + out_ + "}"; }

  private:
    std::string out_;
};
