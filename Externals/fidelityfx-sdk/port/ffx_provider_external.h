// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The provider the driver brings itself, whose declaration AMD leaves out of the sources. No driver of Linux has one.
#pragma once

class ffxProviderExternal final : public ffxProvider
{
public:
    ffxProviderExternal(void*, uint64_t) : ffxProvider(0, 0, "") {}

    bool Valid() const { return false; }

    ffxReturnCode_t CreateContext(ffxContext*, ffxCreateContextDescHeader*, Allocator&) override { return Refusal; }
    ffxReturnCode_t DestroyContext(ffxContext*, Allocator&) override { return Refusal; }
    ffxReturnCode_t Configure(ffxContext*, const ffxConfigureDescHeader*) const override { return Refusal; }
    ffxReturnCode_t Query(ffxContext*, ffxQueryDescHeader*) const override { return Refusal; }
    ffxReturnCode_t Dispatch(ffxContext*, const ffxDispatchDescHeader*) const override { return Refusal; }

private:
    static constexpr ffxReturnCode_t Refusal = FFX_API_RETURN_NO_PROVIDER;
};
