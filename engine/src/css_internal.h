#pragma once
#include "css.h"

#include <string>
#include <vector>

namespace swv {

// Internal helpers shared by the CSS translation units.
std::string trim_css(std::string_view s);
std::vector<std::string> split_css_ws(std::string_view s);
std::string resolve_var(std::string_view value, const ComputedStyle& style);

// Apply a single declaration to `s`. Returns true if the property was recognized.
bool apply_property(ComputedStyle& s, const std::string& name, const std::string& value,
                    const ComputedStyle& parent, float vw, float vh, float root_font_size,
                    bool* out_line_height_pending, float* out_line_height_value,
                    bool* out_line_height_unitless);

void finalize_style(ComputedStyle& s, bool line_height_pending, float line_height_value,
                    bool line_height_unitless);

} // namespace swv
