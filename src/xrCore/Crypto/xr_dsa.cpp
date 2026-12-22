#include "stdafx.h"
#include "xr_dsa.h"

namespace crypto
{

xr_dsa::xr_dsa(u8 const p[public_key_length], u8 const q[private_key_length], u8 const g[public_key_length])
{
}

xr_dsa::~xr_dsa()
{
}

shared_str xr_dsa::sign(private_key_t const& priv_key, u8 const* data, u32 const data_size) const
{
    Msg("! [%s] Engine was built without OpenSSL, verifying will always fail.", __FUNCTION__);
    return "";
}

bool xr_dsa::verify(public_key_t const& pub_key, u8 const* data, u32 const data_size, shared_str const& dsign) const
{
    Msg("! [%s] Engine was built without OpenSSL, verifying will always fail.", __FUNCTION__);
    return false;
}
} // namespace crypto
