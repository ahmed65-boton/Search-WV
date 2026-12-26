#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace swv {

std::string ascii_lower(std::string_view s);
bool iequals(std::string_view a, std::string_view b);
bool is_html_space(char c);
std::string trim(std::string_view s);
std::string rtrim(std::string_view s);
bool starts_with_ci(std::string_view s, std::string_view prefix);
bool ends_with_ci(std::string_view s, std::string_view suffix);

std::string utf16_to_utf8(std::wstring_view w);
std::wstring utf8_to_utf16(std::string_view s);
uint32_t decode_utf8(std::string_view s, size_t& i);
void append_utf8(std::string& out, uint32_t cp);

std::string escape_html_text(std::string_view s);
std::string escape_html_attr(std::string_view s);
std::string decode_numeric_entity(uint32_t cp);
bool decode_entity_at(std::string_view s, size_t pos, uint32_t* cp, size_t* len);

bool parse_float_strict(std::string_view s, float* out);
int hex_digit(char c);

// Decode a byte buffer into UTF-8 using a charset label and optional BOM.
std::string decode_to_utf8(std::string_view bytes, std::string_view charset);
// Sniff <meta charset> / http-equiv content-type in the first 1024 bytes.
std::string sniff_html_charset(std::string_view bytes);

} // namespace swv
