#pragma once
#include <vofelo/extensions/manage.hpp>

namespace vofelo::extensions
{
// The manager persists the instance only after this modal edit is accepted.
bool ConfigureInstance(HWND owner, Instance& instance, const Text& text);
} // namespace vofelo::extensions
