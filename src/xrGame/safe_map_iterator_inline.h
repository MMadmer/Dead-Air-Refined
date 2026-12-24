////////////////////////////////////////////////////////////////////////////
//	Module 		: safe_map_iterator_inline.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Safe map iterator template inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#define TEMPLATE_SPEZIALIZATION                                                                                        \
    template <typename _key_type, typename _data_type, typename _predicate, bool use_time_limit, typename _cycle_type, \
        bool use_first_update>

#define CSSafeMapIterator \
    CSafeMapIterator<_key_type, _data_type, _predicate, use_time_limit, _cycle_type, use_first_update>

TEMPLATE_SPEZIALIZATION
IC CSSafeMapIterator::CSafeMapIterator()
{
    m_cycle_count = 0;
    m_first_update = use_first_update;
    m_max_process_time = 0.f;
    update_next();
}

TEMPLATE_SPEZIALIZATION
CSSafeMapIterator::~CSafeMapIterator() {}
TEMPLATE_SPEZIALIZATION
IC void CSSafeMapIterator::add(const _key_type& id, _data_type* value, bool)
{
    _const_iterator I = m_objects.find(id);
    if (I != m_objects.end())
    {
        return;
    }

    bool addition = m_objects.empty();

    m_objects.insert(std::make_pair(id, value));

    if (addition)
        m_next_iterator = m_objects.begin();
}

TEMPLATE_SPEZIALIZATION
IC void CSSafeMapIterator::remove(const _key_type& id, bool)
{
    _iterator I = m_objects.find(id);
    if (I == m_objects.end())
    {
        return;
    }

    if (I == m_next_iterator)
        update_next();

    m_objects.erase(I);

    if (m_objects.empty())
        update_next();
}

TEMPLATE_SPEZIALIZATION
IC void CSSafeMapIterator::update_next()
{
    if (m_objects.empty())
        m_next_iterator = m_objects.begin();
    else
    {
        ++m_next_iterator;
        if (m_next_iterator == m_objects.end())
            m_next_iterator = m_objects.begin();
    }
}

TEMPLATE_SPEZIALIZATION
IC typename CSSafeMapIterator::_iterator& CSSafeMapIterator::next() { return (m_next_iterator); }
TEMPLATE_SPEZIALIZATION
IC void CSSafeMapIterator::start_timer() { m_timer.Start(); }
TEMPLATE_SPEZIALIZATION
IC bool CSSafeMapIterator::time_over()
{
    // On a fixed frame clock the wall clock decides nothing.
    return (use_time_limit && !m_first_update && !CTimerBase::FrameClockActive() &&
        (m_timer.GetElapsed_sec() >= m_max_process_time));
}

TEMPLATE_SPEZIALIZATION
IC void CSSafeMapIterator::set_process_time(const float& process_time) { m_max_process_time = process_time; }
TEMPLATE_SPEZIALIZATION
IC const typename CSSafeMapIterator::_REGISTRY& CSSafeMapIterator::objects() const { return (m_objects); }
TEMPLATE_SPEZIALIZATION
template <typename _update_predicate>
IC u32 CSSafeMapIterator::update(const _update_predicate& predicate, bool const iterate_as_first_time_next_time)
{
    start_timer();
    return (go_on(predicate, iterate_as_first_time_next_time));
}

TEMPLATE_SPEZIALIZATION
template <typename _update_predicate>
IC u32 CSSafeMapIterator::go_on(const _update_predicate& predicate, bool const iterate_as_first_time_next_time)
{
    if (empty())
        return (0);

    ++m_cycle_count;
    _iterator I = next();
    VERIFY(I != m_objects.end());
    u32 i;
    for (i = 0; (I != m_objects.end()) && !time_over() && predicate(I, m_cycle_count, true); ++i)
    {
        update_next();
        predicate(I, m_cycle_count);
        I = next();
    }
    m_first_update = iterate_as_first_time_next_time;
    return (i);
}

TEMPLATE_SPEZIALIZATION
IC void CSSafeMapIterator::clear()
{
    while (!objects().empty())
        remove(objects().begin()->first);
}

TEMPLATE_SPEZIALIZATION
IC bool CSSafeMapIterator::empty() const { return (objects().empty()); }
TEMPLATE_SPEZIALIZATION
IC void CSSafeMapIterator::begin()
{
    m_next_iterator = m_objects.begin();
    m_first_update = true;
}

#undef TEMPLATE_SPEZIALIZATION
#undef CSSafeMapIterator
