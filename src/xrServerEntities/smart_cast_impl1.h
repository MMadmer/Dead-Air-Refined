////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cast_impl1.h
//	Created 	: 17.09.2004
//  Modified 	: 17.09.2004
//	Author		: Dmitriy Iassenev
//	Description : Smart dynamic cast implementation
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef DEBUG
void add_smart_cast_stats(LPCSTR, LPCSTR);
#ifdef SMART_CAST_STATS_ALL
void add_smart_cast_stats_all(LPCSTR, LPCSTR);
#endif
#endif

#ifdef MASTER_GOLD
#define MAX_SEQUENCE_LENGTH 1
#else // #ifdef MASTER_GOLD
#define MAX_SEQUENCE_LENGTH 1
#endif // #ifdef MASTER_GOLD

//#define SHOW_SMART_CAST_UNOPTIMIZED_CASES

namespace SmartDynamicCast
{
template <typename List, typename Target>
struct exists
{
    template <typename P>
    struct iterator
    {
        using Head = typename P::Head;
        using Tail = typename P::Tail;

        template <typename T>
        struct selector
        {
            enum
            {
                value = iterator<Tail>::value
            };
        };

        template <>
        struct selector<Target>
        {
            enum
            {
                value = true
            };
        };

        enum
        {
            value = selector<Head>::value
        };
    };

    template <>
    struct iterator<Loki::NullType>
    {
        enum
        {
            value = false
        };
    };

    enum
    {
        value = iterator<List>::value
    };
};

template <typename List1, typename List2>
struct merge
{
    template <typename T>
    struct iterator
    {
        using result = Loki::Typelist<typename T::Head, typename iterator<typename T::Tail>::result>;
    };

    template <>
    struct iterator<Loki::NullType>
    {
        using result = List2;
    };

    using result = typename iterator<List1>::result;
};

template <typename Base, typename Source>
struct has_conversion
{
    template <typename T>
    struct search_base
    {
        using Head = typename T::Head;
        using Tail = typename T::Tail;

        template <bool>
        struct selector
        {
            using result = typename Head;
        };

        template <>
        struct selector<false>
        {
            using result = typename search_base<Tail>::result;
        };

        using result = typename selector<is_type<Base, typename Head::Head>::value>::result;
    };

    template <>
    struct search_base<Loki::NullType>
    {
        using result = Loki::NullType;
    };

    template <typename T>
    struct search_conversion
    {
        template <bool>
        struct selector
        {
            enum
            {
                value = true
            };
        };

        template <>
        struct selector<false>
        {
            enum
            {
                value = search_conversion<typename T::Tail>::value
            };
        };

        enum
        {
            value = selector<object_type_traits::is_same<typename T::Head, Source>::value>::value
        };
    };

    template <>
    struct search_conversion<Loki::NullType>
    {
        enum
        {
            value = false
        };
    };

    enum
    {
        value = search_conversion<search_base<cast_type_list>::result>::value
    };
};

template <typename T>
struct has_any_conversion
{
    template <typename P>
    struct iterator
    {
        using Head = typename P::Head;
        using Tail = typename P::Tail;

        template <typename Q>
        struct _selector
        {
            enum
            {
                value = iterator<Tail>::value
            };
        };

        template <>
        struct _selector<T>
        {
            enum
            {
                value = true
            };
        };

        enum
        {
            value = _selector<typename Head::Head>::value
        };
    };

    template <>
    struct iterator<Loki::NullType>
    {
        enum
        {
            value = false
        };
    };

    enum
    {
        value = iterator<cast_type_list>::value
    };
};

template <typename Target, typename Source>
struct CMatcher
{
    template <typename T>
    struct CMatchHelper;

    template <typename HeadTail, typename T>
    struct CMatchHelper2
    {
        template <typename P>
        struct CMatchHelper3
        {
            using Head = typename P::Head;
            using Tail = typename P::Tail;
            using PrevHead = typename T::Head;

            template <bool>
            struct selector
            {
                template <bool>
                struct _selector
                {
                    using result = Loki::Typelist<typename PrevHead::Head, Loki::Typelist<Target, Loki::NullType>>;
                };

                template <>
                struct _selector<false>
                {
                    using result = Loki::Typelist<typename PrevHead::Head, Loki::Typelist<Head, Loki::Typelist<Target, Loki::NullType>>>;
                };

                using result = typename _selector<object_type_traits::is_same<Head, typename PrevHead::Head>::value>::result;
            };

            template <>
            struct selector<false>
            {
                using result = typename CMatchHelper3<Tail>::result;
            };

            using result = typename selector<has_conversion<Head, Target>::value>::result;
        };

        template <>
        struct CMatchHelper3<Loki::NullType>
        {
            using result = typename CMatchHelper<typename T::Tail>::result;
        };

        using result = typename CMatchHelper3<HeadTail>::result;
    };

    template <typename T>
    struct CMatchHelper
    {
        using Head = typename T::Head;
        using Tail = typename T::Tail;
        using HeadTail = typename Head::Tail;

        template <bool>
        struct selector
        {
            using result = typename CMatchHelper2<Head, T>::result;
        };

        template <>
        struct selector<false>
        {
            using result = typename CMatchHelper<Tail>::result;
        };

        using result = typename selector<object_type_traits::is_base_and_derived<typename Head::Head, Source>::value || object_type_traits::is_same<typename Head::Head, Source>::value>::result;
    };

    template <>
    struct CMatchHelper<Loki::NullType>
    {
        using result = Loki::NullType;
    };

    using result = typename CMatchHelper<cast_type_list>::result;
};

template <typename Target, typename Source, int max_length, bool can_use_heritage>
struct conversion_sequence
{
    template <typename T>
    struct list_iterator
    {
        using Head = typename T::Head;
        using Tail = typename T::Tail;
        using HeadTail = typename Head::Tail;

        template <typename T, int length, bool use_heritage>
        struct helper
        {
            using search_result = typename conversion_sequence<Target, T, length, use_heritage>::result;

            template <bool>
            struct selector
            {
                using result = typename list_iterator<Tail>::result;
            };

            template <>
            struct selector<false>
            {
                using result = search_result;
            };

            using result = typename selector<is_type<Loki::NullType, search_result>::value>::result;
        };

        template <bool>
        struct selector
        {
            using helper_result = typename helper<typename Head::Head, max_length, false>::result;

            template <bool>
            struct _selector
            {
                using result = helper_result;
            };

            template <>
            struct _selector<false>
            {
                using result = typename list_iterator<Tail>::result;
            };

            using result = typename _selector<!is_type<Loki::NullType, helper_result>::value>::result;
        };

        template <>
        struct selector<false>
        {
            template <bool>
            struct _selector
            {
                using helper_result = typename helper<typename Head::Head, max_length - 1, true>::result;

                template <bool>
                struct _selector2
                {
                    using result = Loki::Typelist<Source, helper_result>;
                };

                template <>
                struct _selector2<false>
                {
                    using result = typename list_iterator<Tail>::result;
                };

                using result = typename _selector2<!is_type<Loki::NullType, helper_result>::value>::result;
            };

            template <>
            struct _selector<false>
            {
                using result = typename list_iterator<Tail>::result;
            };

            using result = typename _selector<has_conversion<Source, typename Head::Head>::value>::result;
        };

        using result = typename selector<can_use_heritage && object_type_traits::is_base_and_derived<typename Head::Head, Source>::value>::result;
    };

    template <>
    struct list_iterator<Loki::NullType>
    {
        using result = Loki::NullType;
    };

    template <int length>
    struct selector
    {
        static_assert(length > 1, "Internal error, please report.");

        using nearest = typename selector<1>::result;

        template <bool>
        struct _selector
        {
            using result = nearest;
        };

        template <>
        struct _selector<false>
        {
            using result = typename list_iterator<cast_type_list>::result;
        };

        using result = typename _selector<!is_type<Loki::NullType, nearest>::value>::result;
    };

    template <>
    struct selector<1>
    {
        using result = typename CMatcher<Target, Source>::result;
    };

    template <>
    struct selector<0>
    {
        using result = Loki::NullType;
    };

    using result = typename selector<max_length>::result;
};

template <typename T1, typename T2>
struct get_conversion_sequence
{
    using result = typename conversion_sequence<T1, T2, MAX_SEQUENCE_LENGTH, true>::result;
};

template <typename T, typename Target>
struct CSmartCaster
{
    using Head = typename T::Head;
    using Tail = typename T::Tail;
    using NextHead = typename Tail::Head;

    template <typename P>
    struct CHelper
    {
        IC static Target* smart_cast(Head* p)
        {
            return (CSmartCaster<Tail, Target>::smart_cast(SmartDynamicCast::smart_cast<NextHead>(p)));
        }
    };

    template <>
    struct CHelper<Loki::NullType>
    {
        IC static Target* smart_cast(Head* p) { return (SmartDynamicCast::smart_cast<Target>(p)); }
    };

    IC static Target* smart_cast(Head* p)
    {
        if (!p)
            return (reinterpret_cast<Target*>(p));
        return (CHelper<typename Tail::Tail>::smart_cast(p));
    }
};

template <typename T1, typename T2>
struct CSmartMatcher
{
    template <typename T3>
    IC static T1* smart_cast(T2* p)
    {
        return (CSmartCaster<T3, T1>::smart_cast(static_cast<typename T3::Head*>(p)));
    }

    template <>
    IC static T1* smart_cast<Loki::NullType>(T2* p)
    {
#ifdef SHOW_SMART_CAST_UNOPTIMIZED_CASES
#pragma todo("Dima to all : this smart_cast is not optimized!")
#endif
#ifdef DEBUG
        add_smart_cast_stats(typeid(T2*).name(), typeid(T1*).name());
#endif
        return (dynamic_cast<T1*>(p));
    }
};

template <typename T1, typename T2>
struct CHelper1
{
    template <bool base>
    IC static T1* smart_cast(T2* p)
    {
        return (CSmartMatcher<T1, T2>::smart_cast<get_conversion_sequence<T1, T2>::result>(p));
    }

    template <>
    IC static T1* smart_cast<true>(T2* p)
    {
        return (static_cast<T1*>(p));
    }
};

template <typename T1, typename T2>
IC T1* smart_cast(T2* p)
{
    return (CHelper1<T1, T2>::smart_cast < object_type_traits::is_base_and_derived<T1, T2>::value ||
        object_type_traits::is_same<T1, T2>::value > (p));
}

template <typename T2>
struct CHelper2
{
    template <typename T1>
    IC static T1* smart_cast(T2* p)
    {
        static_assert(!std::is_const_v<T2> || std::is_const_v<T1>, "Cannot use smart cast to convert const to non const");
        using _T1 = std::remove_const_t<T1>;
        using _T2 = std::remove_const_t<T2>;
#ifdef DEBUG
        T1* temp = SmartDynamicCast::smart_cast<_T1>(const_cast<_T2*>(p));
        T1* test = dynamic_cast<T1*>(p);
        VERIFY2(temp == test, make_string("SmartCast<%s*>(%s*) FAILED (result differs from the dynamic_cast) or object "
                                          "is CORRUPTED (0x%08x -> 0x%08x)!",
                                  typeid(T1).name(), typeid(T2).name(), *(u32*)&test, *(u32*)&temp));
        return (temp);
#else
        return (SmartDynamicCast::smart_cast<_T1>(const_cast<_T2*>(p)));
#endif
    }

    template <>
    IC static void* smart_cast<void>(T2* p)
    {
#ifdef SHOW_SMART_CAST_UNOPTIMIZED_CASES
#pragma todo("Dima to all : this smart_cast is not optimized!")
#endif
#ifdef DEBUG
        add_smart_cast_stats(typeid(T2*).name(), typeid(void*).name());
#endif
        if (!p)
            return nullptr;
        return (dynamic_cast<void*>(p));
    }
};
};

template <typename T1, typename T2>
IC T1 smart_cast(T2* p)
{
#ifdef PURE_DYNAMIC_CAST_COMPATIBILITY_CHECK
    static_assert(std::is_pointer_v<T1>, "Invalid target type for dynamic_cast");
    static_assert(std::is_void_v<std::remove_pointer_t<T1>> || std::is_polymorphic_v<std::remove_pointer_t<T1>>, "Invalid target type for dynamic_cast");
    static_assert(std::is_polymorphic_v<T2>, "Invalid source type for dynamic_cast");
#endif
#ifdef SMART_CAST_STATS_ALL
    add_smart_cast_stats_all(typeid(T2*).name(), typeid(T1).name());
#endif
    if (!p)
        return (reinterpret_cast<T1>(p));
    return (SmartDynamicCast::CHelper2<T2>::smart_cast<std::remove_pointer_t<T1>>(p));
}

template <typename T1, typename T2>
IC T1 smart_cast(T2& p)
{
#ifdef PURE_DYNAMIC_CAST_COMPATIBILITY_CHECK
    static_assert(std::is_reference_v<T1>, "Invalid target type for dynamic_cast");
    static_assert(std::is_polymorphic_v<std::remove_reference_t<T1>>, "Invalid target type_for_Dynamic_Cast");
    static_assert(std::is_polymorphic_v<T2>, "Invalid source type for dynamic_cast");
#endif
#ifdef SMART_CAST_STATS_ALL
    add_smart_cast_stats_all(typeid(T2*).name(), typeid(std::remove_reference_t<T1>*).name());
#endif
    return (*SmartDynamicCast::CHelper2<T2>::smart_cast<std::remove_reference_t<T1>>(&p));
}

#ifdef XRGAME_EXPORTS
template <>
extern CGameObject* SmartDynamicCast::smart_cast<CGameObject, IGameObject>(IGameObject* p);
#endif
