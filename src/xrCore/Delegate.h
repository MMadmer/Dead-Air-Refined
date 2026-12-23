// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <concepts>
#include <cstddef>
#include <type_traits>
#include <utility>

template <typename Signature>
class Delegate;

// Whom to call and how: an object with one of its methods, or a function. Two pointers, no heap; two delegates are
// equal when they call the same method of the same object. The object has to outlive the delegate.
template <typename Result, typename... Args>
class Delegate<Result(Args...)>
{
    using Function = Result(Args...);
    using Stub = Result(const void*, Args...);

    const void* m_target{};
    Stub* m_stub{};

    Delegate(const void* target, Stub* stub) noexcept : m_target(target), m_stub(stub) {}

public:
    Delegate() = default;
    Delegate(std::nullptr_t) noexcept {}

    Delegate(Function* function) noexcept : m_target(reinterpret_cast<const void*>(function))
    {
        if (function)
        {
            m_stub = [](const void* target, Args... args) -> Result {
                return reinterpret_cast<Function*>(const_cast<void*>(target))(std::forward<Args>(args)...);
            };
        }
    }

    // A lambda that captures nothing.
    template <typename Callable>
        requires(std::is_class_v<Callable> && std::convertible_to<Callable, Function*>)
    Delegate(const Callable& callable) noexcept : Delegate(static_cast<Function*>(callable))
    {
    }

    template <auto Method, typename Object>
    [[nodiscard]] static Delegate Of(Object* object) noexcept
    {
        return { object, [](const void* target, Args... args) -> Result {
                    auto* self = static_cast<Object*>(const_cast<void*>(target));
                    return (self->*Method)(std::forward<Args>(args)...);
                } };
    }

    Result operator()(Args... args) const { return m_stub(m_target, std::forward<Args>(args)...); }

    [[nodiscard]] bool operator==(const Delegate&) const = default;
    [[nodiscard]] explicit operator bool() const noexcept { return m_stub; }
    [[nodiscard]] bool empty() const noexcept { return !m_stub; }
    void clear() noexcept { *this = {}; }
};

namespace detail
{
template <typename Method>
struct DelegateOf;

template <typename Object, typename Result, typename... Args>
struct DelegateOf<Result (Object::*)(Args...)>
{
    using type = Delegate<Result(Args...)>;
    using Class = Object;
};

template <typename Object, typename Result, typename... Args>
struct DelegateOf<Result (Object::*)(Args...) const>
{
    using type = Delegate<Result(Args...)>;
    using Class = Object;
};

template <typename Object, typename Result, typename... Args>
struct DelegateOf<Result (Object::*)(Args...) noexcept>
{
    using type = Delegate<Result(Args...)>;
    using Class = Object;
};

template <typename Object, typename Result, typename... Args>
struct DelegateOf<Result (Object::*)(Args...) const noexcept>
{
    using type = Delegate<Result(Args...)>;
    using Class = Object;
};
} // namespace detail

// MakeDelegate<&CWindow::OnClose>(this)
// The object is kept as the class the method belongs to: a delegate made in a derived class equals the one its base makes.
template <auto Method>
[[nodiscard]] auto MakeDelegate(typename detail::DelegateOf<decltype(Method)>::Class* object) noexcept
{
    return detail::DelegateOf<decltype(Method)>::type::template Of<Method>(object);
}
