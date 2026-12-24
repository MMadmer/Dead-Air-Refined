#pragma once

// Tries to match C11 strcpy_s behaviour
// First source string pointer is allowed to be equal to dest string pointer,
// behaviour for other cases of string overlapping is undefined.
template <typename... Args>
pstr strconcat(size_t dest_sz, const pstr dest, const Args... sources)
{
    constexpr size_t MAXIMUM_ADEQUATE_STRING_SIZE = 256UL << 20; // 256 MB

    R_ASSERT1_CURE(dest && dest_sz > 0, return nullptr);

    R_ASSERT2_CURE(dest_sz < MAXIMUM_ADEQUATE_STRING_SIZE,
        "Isn't it too much to take more than 256 MB for a single string?\n"
        "If you really need the string THAT BIG, please report.",
    {
        dest[0] = '\0';
        return dest;
    });

    cpcstr dest_end = dest + dest_sz - 1;
    pstr current = dest;

    for (pcstr source : { static_cast<cpcstr>(sources)... })
    {
        R_ASSERT1_CURE(source,
        {
            dest[0] = '\0';
            return dest;
        });

        while (*source)
        {
            R_ASSERT1_CURE(current != dest_end,
            {
                dest[0] = '\0';
                return dest;
            });
            *current = *source;
            ++current;
            ++source;
        }
    }

    *current = '\0';
    return dest;
}

template <size_t Size, typename... Args>
pstr strconcat(char (&dest)[Size], const Args... sources)
{
    strconcat(Size, dest, std::forward<const Args>(sources)...);
    return dest;
}

#define STRCONCAT(dest, ...)                                                \
    do                                                                      \
    {                                                                       \
        xray::core::detail::string_tupples tupplesUniqueId(__VA_ARGS__);    \
        (dest) = static_cast<pstr>(xr_alloca(tupplesUniqueId.size()));      \
        tupplesUniqueId.concat(dest);                                       \
    } while (0)

#include "string_concatenations_inline.h"

