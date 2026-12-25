#include "stdafx.h"
#include "xr_token.h"

pcstr get_token_name(const xr_token* tokens, int key)
{
    for (size_t k = 0; tokens[k].name; ++k)
        if (key == tokens[k].id)
            return tokens[k].name;
    return "";
}
