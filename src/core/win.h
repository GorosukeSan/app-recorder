// Windows and C++/WinRT basics shared by every module.
#pragma once
#include <windows.h>
#include <unknwn.h>
#include <winrt/base.h>

#include <memory>
#include <type_traits>

struct GdiDeleter {
    template <class T> void operator()(T object) const noexcept { DeleteObject(object); }
};
// Owns an HBRUSH, HFONT or HBITMAP.
template <class T> using UniqueGdi = std::unique_ptr<std::remove_pointer_t<T>, GdiDeleter>;
