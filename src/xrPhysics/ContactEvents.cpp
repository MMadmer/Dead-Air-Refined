// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "ContactEvents.h"

void CPHContactEvents::tell()
{
    // A listener may move the world on: what is met then is told after what is being told now.
    if (m_telling)
        return;
    m_telling = true;
    while (!m_kept.empty())
    {
        m_told.swap(m_kept);
        for (const Event& event : m_told)
            std::visit([](const auto& met) { met.listener(met.contact); }, event);
        m_told.clear();
    }
    m_telling = false;
}
