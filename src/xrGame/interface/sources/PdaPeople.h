// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace sources
{
// The texture of the patch of a faction. Empty: it has none.
shared_str sign_of_faction(const shared_str& faction);

// The relations with the companions, the contacts, the encyclopaedia: a part of the pages of the PDA.
void attach_pda_people();
void detach_pda_people();
} // namespace sources
