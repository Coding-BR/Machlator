#pragma once

#include <locale.h>

#include <string>
#include <string_view>

namespace machlator::darwin {

void init_guest_locale();
bool is_mac_locale_name(std::string_view name);
char* guest_setlocale(int darwin_category, const char* name);
std::string host_charset_name(const char* name);
locale_t guest_newlocale(int darwin_mask, const char* name, locale_t base);

}  // namespace machlator::darwin
