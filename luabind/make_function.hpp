// Copyright Daniel Wallin 2008. Use, modification and distribution is
// subject to the Boost Software License, Version 1.0. (See accompanying
// file LICENSE_1_0.txt or copy at http://www.boost.org/LICENSE_1_0.txt)

#ifndef LUABIND_MAKE_FUNCTION_081014_HPP
#define LUABIND_MAKE_FUNCTION_081014_HPP

#include <luabind/config.hpp>
#include <luabind/detail/object.hpp>
#include <luabind/detail/call.hpp>
#include <luabind/detail/deduce_signature.hpp>
#include <luabind/detail/format_signature.hpp>

namespace luabind {

	namespace detail
	{
# ifndef LUABIND_NO_EXCEPTIONS
		LUABIND_API void handle_exception_aux(lua_State* L);
# endif

		// MSVC complains about member being sensitive to alignment (C4121)
		// when F is a pointer to member of a class with virtual bases.
# ifdef _MSC_VER
#  pragma pack(push)
#  pragma pack(16)
# endif

		template <class F, class Signature, class InjectorList>
		struct function_object_impl final : function_object
		{
			explicit function_object_impl(F f)
				: function_object(signature_text<Signature>::types), f(f)
			{}

			int call(lua_State* L, invoke_context& ctx, const int args) const override
			{
				return invoke_struct<InjectorList, Signature, F>::call(L, *this, ctx, f, args);
			}

			mutable F f;
		};

# ifdef _MSC_VER
#  pragma pack(pop)
# endif

		template <class F, typename... SignatureElements, typename... PolicyInjectors>
		function_object* new_function(F f, meta::type_list<SignatureElements...>, meta::type_list<PolicyInjectors...>)
		{
			return luabind_new<function_object_impl<F, meta::type_list<SignatureElements...>, meta::type_list<PolicyInjectors...>>>(f);
		}

		LUABIND_API object make_function_aux(lua_State* L, function_object* impl, bool default_scope = false);
		LUABIND_API void add_overload(object const&, char const*, object const&);

	} // namespace detail

	template <class F, typename... SignatureElements, typename... PolicyInjectors >
	object make_function(lua_State* L, F f, bool default_scope, meta::type_list< SignatureElements... > signature, meta::type_list< PolicyInjectors... > policies)
	{
		return detail::make_function_aux(L, detail::new_function(f, signature, policies), default_scope);
	}

	template <class F, typename... PolicyInjectors >
    object make_function(lua_State* L, F f, bool default_scope, meta::type_list< PolicyInjectors... >)
	{
		return make_function(L, f, default_scope, deduce_signature_t<F>(), meta::type_list< PolicyInjectors... >());
	}

	template <class F>
	object make_function(lua_State* L, F f, bool default_scope)
	{
		return make_function(L, f, default_scope, deduce_signature_t<F>(), no_policies());
	}

} // namespace luabind

#endif // LUABIND_MAKE_FUNCTION_081014_HPP

